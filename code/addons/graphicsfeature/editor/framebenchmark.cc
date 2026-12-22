//------------------------------------------------------------------------------
//  @file graphicsfeature/editor/framebenchmark.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "graphicsfeature/editor/framebenchmark.h"

#if WITH_NEBULA_EDITOR
#include "coregraphics/graphicsdevice.h"
#include "graphics/graphicsserver.h"
#include "graphics/view.h"
#include "io/ioserver.h"
#include "io/textwriter.h"
#include "math/scalar.h"
#include "neweditor/api/shell.h"
#include "neweditor/console/editorcommands.h"
#include "resources/resourceserver.h"
#include "threading/thread.h"
#include "visibility/visibilitycontext.h"

namespace GraphicsFeature
{

/// how many frames in a row nothing may load and the number of nodes may not change
static const SizeT StableFrames = 60;
/// frames after that which are not recorded, texture streaming and the gpu clocks settle in them
static const SizeT WarmUpFrames = 60;
/// a scene that is still not settled after this many seconds is recorded anyway, and the file says so
static const Timing::Time MaxWaitTime = 300.0;
/// the time a column has when no job of the kind ran in the frame
static const float NoTime = -1.0f;

Editor::Shell* FrameBenchmark::core = nullptr;
FrameBenchmark::State FrameBenchmark::state = FrameBenchmark::Idle;
Util::String FrameBenchmark::path;
SizeT FrameBenchmark::numFrames = 0;
bool FrameBenchmark::recordScopes = true;
Util::String FrameBenchmark::commandWhenDone;
bool FrameBenchmark::sceneSettled = false;
SizeT FrameBenchmark::stableFrames = 0;
SizeT FrameBenchmark::warmUpFrames = 0;
SizeT FrameBenchmark::lastNumNodes = 0;
Timing::Timer FrameBenchmark::timer;
Timing::Time FrameBenchmark::waitStart = 0.0;
Timing::Time FrameBenchmark::lastUpdateEnd = 0.0;
Util::Array<Util::String> FrameBenchmark::columns;
Util::Dictionary<Util::StringAtom, IndexT> FrameBenchmark::columnLookup;
Util::Dictionary<const char*, IndexT> FrameBenchmark::mainColumns;
Util::Dictionary<const char*, FrameBenchmark::JobColumns> FrameBenchmark::jobColumns;
Util::Array<Util::Array<float>> FrameBenchmark::rows;

//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::Setup(Editor::Shell* core)
{
    FrameBenchmark::core = core;
    core->GetCommands().Register("bench", "bench <file> [frames] [noscopes] [then <command>] - wait for the scene to load, then record the times of a number of frames into a csv file. 'noscopes' turns the profiler's scopes off while it records, the command after 'then' runs when the file is written",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromFunction<&FrameBenchmark::CommandBench>());
}

//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::CommandBench(const Util::Array<Util::String>& args)
{
    if (args.IsEmpty() || state != Idle)
    {
        core->Log(Editor::LogMessageType::N_WARNING, state != Idle ? "bench is already running" : "bench <file> [frames] [noscopes] [then <command>]");
        return;
    }

    path = args[0];
    numFrames = 1000;
    recordScopes = true;
    commandWhenDone.Clear();
    for (IndexT i = 1; i < args.Size(); i++)
    {
        if (args[i] == "noscopes")
        {
            recordScopes = false;
        }
        else if (args[i] == "then")
        {
            for (i++; i < args.Size(); i++)
            {
                commandWhenDone.Append(args[i]);
                commandWhenDone.Append(" ");
            }
        }
        else if (args[i].IsValidInt() && args[i].AsInt() > 0)
        {
            numFrames = args[i].AsInt();
        }
        else
        {
            core->Log(Editor::LogMessageType::N_WARNING, Util::String("bench doesn't know ") + args[i]);
            return;
        }
    }

    columns.Clear();
    columnLookup.Clear();
    mainColumns.Clear();
    jobColumns.Clear();
    rows.Clear();
    rows.Reserve(numFrames);

    stableFrames = 0;
    warmUpFrames = 0;
    lastNumNodes = 0;
    sceneSettled = false;
    if (!timer.Running())
    {
        timer.Start();
    }
    waitStart = timer.GetTime();
    state = WaitForScene;
    core->Log(Editor::LogMessageType::N_SYSTEM, "bench: waiting for the scene to load");
}

//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::Update()
{
    if (state == Idle)
    {
        return;
    }

    const Timing::Time now = timer.GetTime();
    if (state == WaitForScene)
    {
        Util::Array<SizeT> visibleNodes;
        const SizeT numNodes = Visibility::ObserverContext::GetStatistics(visibleNodes);
        const bool stable = numNodes > 0 && numNodes == lastNumNodes && !Resources::ResourceServer::Instance()->HasPendingResources();
        stableFrames = stable ? stableFrames + 1 : 0;
        lastNumNodes = numNodes;
        sceneSettled = stableFrames >= StableFrames;
        if (sceneSettled || now - waitStart > MaxWaitTime)
        {
            Profiling::ProfilingSetEnabled(recordScopes);
            state = WarmUp;
        }
    }
    else if (state == WarmUp)
    {
        warmUpFrames++;
        if (warmUpFrames >= WarmUpFrames)
        {
            core->Log(Editor::LogMessageType::N_SYSTEM, "bench: recording");
            state = Record;
        }
    }
    else if (state == Record)
    {
        RecordFrame(now - lastUpdateEnd);
        if (rows.Size() >= numFrames)
        {
            Finish();
        }
    }
    lastUpdateEnd = timer.GetTime();
}

//------------------------------------------------------------------------------
/**
*/
IndexT
FrameBenchmark::Column(const Util::String& name)
{
    const Util::StringAtom key(name);
    const IndexT index = columnLookup.FindIndex(key);
    if (index != InvalidIndex)
    {
        return columnLookup.ValueAtIndex(index);
    }

    // the name of a gpu marker can have commas in it, which separate the columns of the file
    Util::String columnName = name;
    columnName.ReplaceChars(",", ';');

    const IndexT column = columns.Size();
    columns.Append(columnName);
    columnLookup.Add(key, column);
    return column;
}

//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::Add(IndexT column, float value)
{
    Util::Array<float>& row = rows.Back();
    while (row.Size() <= column)
    {
        row.Append(0.0f);
    }
    row[column] += value;
}

//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::AddMainScope(const Profiling::ProfilingScope& scope)
{
    IndexT index = mainColumns.FindIndex(scope.name);
    if (index == InvalidIndex)
    {
        mainColumns.Add(scope.name, Column(Util::Format("main/%s", scope.name)));
        index = mainColumns.FindIndex(scope.name);
    }
    Add(mainColumns.ValueAtIndex(index), (float)(scope.duration * 1000.0));

    for (const Profiling::ProfilingScope& child : scope.children)
    {
        AddMainScope(child);
    }
}

//------------------------------------------------------------------------------
/**
    A row starts with zeros, so the begin and the end are kept one higher than they are, and zero
    says that no job of the kind ran. Finish takes the one off again.
*/
void
FrameBenchmark::AddJobScope(const Profiling::ProfilingScope& scope)
{
    IndexT index = jobColumns.FindIndex(scope.name);
    if (index == InvalidIndex)
    {
        JobColumns added;
        added.time = Column(Util::Format("job/%s", scope.name));
        added.begin = Column(Util::Format("job_begin/%s", scope.name));
        added.end = Column(Util::Format("job_end/%s", scope.name));
        jobColumns.Add(scope.name, added);
        index = jobColumns.FindIndex(scope.name);
    }

    const JobColumns& column = jobColumns.ValueAtIndex(index);
    Add(column.time, (float)(scope.duration * 1000.0));
    // makes the row long enough for both
    Add(column.begin, 0.0f);
    Add(column.end, 0.0f);

    Util::Array<float>& row = rows.Back();
    const float begin = (float)(scope.start * 1000.0) - NoTime;
    const float end = (float)((scope.start + scope.duration) * 1000.0) - NoTime;
    row[column.begin] = row[column.begin] == 0.0f ? begin : Math::min(row[column.begin], begin);
    row[column.end] = Math::max(row[column.end], end);

    for (const Profiling::ProfilingScope& child : scope.children)
    {
        AddJobScope(child);
    }
}

#if NEBULA_ENABLE_PROFILING
//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::AddMarker(const char* prefix, const CoreGraphics::FrameProfilingMarker& marker)
{
    Add(Column(Util::Format("%s/%s", prefix, marker.name.AsCharPtr())), (float)(marker.duration / 1000000.0));
    for (const CoreGraphics::FrameProfilingMarker& child : marker.children)
    {
        AddMarker(prefix, child);
    }
}
#endif

//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::RecordFrame(double frameTime)
{
    rows.Append(Util::Array<float>());
    Add(Column("frame"), (float)(frameTime * 1000.0));

    Util::Array<SizeT> visibleNodes;
    Add(Column("count/nodes"), (float)Visibility::ObserverContext::GetStatistics(visibleNodes));
    for (IndexT i = 0; i < visibleNodes.Size(); i++)
    {
        Add(Column("count/visible_all"), (float)visibleNodes[i]);
        Add(Column(Util::Format("count/visible_%d", i)), (float)visibleNodes[i]);
    }

    // the window manager can overrule the size the window asks for, so the size of the views is recorded
    const char* viewNames[] = { "mainview", "editorview" };
    for (const char* viewName : viewNames)
    {
        const Graphics::ViewId view = Graphics::GraphicsServer::Instance()->GetView(viewName);
        const bool drawn = view != Graphics::InvalidViewId && Graphics::ViewIsEnabled(view);
        Add(Column(Util::Format("count/%s_width", viewName)), drawn ? (float)Graphics::ViewGetViewport(view).width() : 0.0f);
        Add(Column(Util::Format("count/%s_height", viewName)), drawn ? (float)Graphics::ViewGetViewport(view).height() : 0.0f);
    }

#if NEBULA_ENABLE_PROFILING
    const IndexT jobBusy = Column("job_busy");
    for (const Profiling::ProfilingContext& context : Profiling::ProfilingGetContexts())
    {
        const Util::String threadName = context.threadName.AsString();
        // this runs on the main thread. It can be registered more than once, only the last one gets the scopes
        if (context.threadId == Threading::Thread::GetMyThreadId())
        {
            for (const Profiling::ProfilingScope& scope : context.topLevelScopes)
            {
                AddMainScope(scope);
            }
        }
        else if (threadName.BeginsWithString("JobSystem"))
        {
            for (const Profiling::ProfilingScope& scope : context.topLevelScopes)
            {
                Add(jobBusy, (float)(scope.duration * 1000.0));
                AddJobScope(scope);
            }
        }
    }

    const CoreGraphics::QueueType queues[] = { CoreGraphics::GraphicsQueueType, CoreGraphics::ComputeQueueType };
    const char* prefixes[] = { "gpu", "gpu_compute" };
    for (IndexT i = 0; i < 2; i++)
    {
        const Util::Array<CoreGraphics::FrameProfilingMarker>& markers = CoreGraphics::GetProfilingMarkers(queues[i]);
        uint64_t begin = UINT64_MAX;
        uint64_t end = 0;
        for (const CoreGraphics::FrameProfilingMarker& marker : markers)
        {
            begin = Math::min(begin, marker.start);
            end = Math::max(end, marker.start + marker.duration);
            AddMarker(prefixes[i], marker);
        }
        if (!markers.IsEmpty())
        {
            Add(Column(Util::Format("%s_total", prefixes[i])), (float)((end - begin) / 1000000.0));
        }
    }
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
FrameBenchmark::Finish()
{
    state = Idle;
    Profiling::ProfilingSetEnabled(true);

    IO::URI uri(path);
    if (uri.Scheme().IsEmpty())
    {
        uri = IO::URI(Util::String("file://") + path);
    }

    Ptr<IO::Stream> stream = IO::CreateStream(uri);
    stream->SetAccessMode(IO::Stream::WriteAccess);
    Ptr<IO::TextWriter> writer = IO::TextWriter::Create();
    writer->SetStream(stream);
    if (writer->Open())
    {
#if NEBULA_DEBUG
        const int debugBuild = 1;
#else
        const int debugBuild = 0;
#endif
        writer->WriteLine(Util::Format("# settled=%d scopes=%d debug=%d frames=%d", sceneSettled ? 1 : 0, recordScopes ? 1 : 0, debugBuild, rows.Size()));
        for (const Profiling::ProfilingContext& context : Profiling::ProfilingGetContexts())
        {
            writer->WriteLine(Util::Format("# thread '%s' priority=%d scopes=%d", context.threadName.Value(), context.priority, context.topLevelScopes.Size()));
        }
        writer->WriteLine(Util::String::Concatenate(columns, ","));
        for (const Util::Array<float>& row : rows)
        {
            Util::String line;
            for (IndexT i = 0; i < columns.Size(); i++)
            {
                float value = i < row.Size() ? row[i] : 0.0f;
                if (columns[i].BeginsWithString("job_begin/") || columns[i].BeginsWithString("job_end/"))
                {
                    value += NoTime;
                }
                line.Append(Util::Format(i == 0 ? "%.4f" : ",%.4f", value));
            }
            writer->WriteLine(line);
        }
        writer->Close();
        core->Log(Editor::LogMessageType::N_SYSTEM, Util::Format("bench: wrote %d frames to %s", rows.Size(), path.AsCharPtr()));
    }
    else
    {
        core->Log(Editor::LogMessageType::N_ERROR, Util::String("bench: could not write ") + path);
    }
    rows.Clear();

    if (!commandWhenDone.IsEmpty())
    {
        core->ExecuteCommand(commandWhenDone);
    }
}

} // namespace GraphicsFeature
#endif // WITH_NEBULA_EDITOR
