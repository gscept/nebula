#pragma once
//------------------------------------------------------------------------------
/**
    @class GraphicsFeature::FrameBenchmark

    Records the time of a number of frames, and what the time went to, into a csv file with a row
    per frame. The editor's 'bench' command starts it.

    It first waits until the scene has finished loading. The rows stay in memory until the last
    frame, so the file is not written while frames are measured, and the time the recorder itself
    takes is not part of the frame time.

    The columns, times are in milliseconds:
        frame               the whole frame
        main/<scope>        a scope on the main thread, its children included
        job/<scope>         a scope on the job threads, summed over the threads
        job_begin/<scope>   when the first of these jobs started, from the start of the frame
        job_end/<scope>     when the last of these jobs ended, from the start of the frame
        job_busy            everything the job threads did
        gpu/<marker>        a marker on the graphics queue, its children included
        gpu_compute/<marker> the same for the compute queue
        gpu_total, gpu_compute_total  from the first to the last timestamp of the queue
        count/<name>        nodes, what every observer sees of them, and the size of the views

    The gpu columns are of a frame a few frames back, when the gpu had finished with it. Over a run
    this makes no difference, but a single row doesn't describe the same frame on both sides.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#if WITH_NEBULA_EDITOR
#include "coregraphics/commandbuffer.h"
#include "profiling/profiling.h"
#include "timing/timer.h"
#include "util/array.h"
#include "util/dictionary.h"
#include "util/string.h"
#include "util/stringatom.h"

namespace Editor
{
class Shell;
}

namespace GraphicsFeature
{

class FrameBenchmark
{
public:
    /// register the console command
    static void Setup(Editor::Shell* core);
    /// record the last frame, called at the start of every frame
    static void Update();

private:
    enum State
    {
        Idle,
        WaitForScene,
        WarmUp,
        Record
    };

    /// bench <file> [frames] [noscopes] [then <command>]
    static void CommandBench(const Util::Array<Util::String>& args);
    /// the column with a name, made when it is new
    static IndexT Column(const Util::String& name);
    /// add to a value of the row that is recorded
    static void Add(IndexT column, float value);
    /// add a main thread scope and its children
    static void AddMainScope(const Profiling::ProfilingScope& scope);
    /// add a scope of a job thread and its children
    static void AddJobScope(const Profiling::ProfilingScope& scope);
#if NEBULA_ENABLE_PROFILING
    /// add a gpu marker and its children
    static void AddMarker(const char* prefix, const CoreGraphics::FrameProfilingMarker& marker);
#endif
    /// record what the last frame left behind
    static void RecordFrame(double frameTime);
    /// write the file and stop
    static void Finish();

    struct JobColumns
    {
        IndexT time, begin, end;
    };

    static Editor::Shell* core;
    static State state;
    static Util::String path;
    static SizeT numFrames;
    static bool recordScopes;
    static Util::String commandWhenDone;
    static bool sceneSettled;

    static SizeT stableFrames;
    static SizeT warmUpFrames;
    static SizeT lastNumNodes;
    static Timing::Timer timer;
    static Timing::Time waitStart;
    static Timing::Time lastUpdateEnd;

    static Util::Array<Util::String> columns;
    static Util::Dictionary<Util::StringAtom, IndexT> columnLookup;
    /// a scope's name is a pointer that stays the same, so its column is found without the string
    static Util::Dictionary<const char*, IndexT> mainColumns;
    static Util::Dictionary<const char*, JobColumns> jobColumns;
    static Util::Array<Util::Array<float>> rows;
};

} // namespace GraphicsFeature
#endif // WITH_NEBULA_EDITOR
//------------------------------------------------------------------------------
