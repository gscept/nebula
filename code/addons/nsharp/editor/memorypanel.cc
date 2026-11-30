//------------------------------------------------------------------------------
//  @file nsharp/editor/memorypanel.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "memorypanel.h"

#if WITH_NEBULA_EDITOR
#include "math/scalar.h"
#include "math/vec4.h"
#include "memory/memory.h"
#include "neweditor/api/shell.h"
#include "neweditor/base/palette.h"
#include "neweditor/console/editorcommands.h"
#include "util/delegate.h"
#include "imgui.h"

namespace Scripting
{

__ImplementClass(Scripting::MemoryProfilerPanel, 'NSMP', Editor::EditorPanel);

// The height one graph takes
static const float GraphHeight = 90.0f;

// The generations the runtime reports, in the order it reports them
static const char* GenerationNames[] = { "Gen0", "Gen1", "Gen2", "LOH", "POH" };

// The color each graph is drawn with
static const ImVec4 AllocatedColor = Editor::ColorFromHex(Editor::PaletteAccent);
static const ImVec4 FrameAllocColor = Editor::ColorFromHex(Editor::PaletteWarning);
static const ImVec4 PauseColor = Editor::ColorFromHex(Editor::PaletteError);

// The color a collection mark is drawn with, by generation
static const ImVec4 MarkColors[] = {
    Editor::ColorFromHex(Editor::PaletteAccent),
    Editor::ColorFromHex(Editor::PaletteWarning),
    Editor::ColorFromHex(Editor::PaletteError),
    Editor::ColorFromHex(Editor::PaletteMuted),
    Editor::ColorFromHex(Editor::PaletteBorder),
};

//------------------------------------------------------------------------------
/**
*/
static Util::String
FormatBytes(uint64_t bytes)
{
    if (bytes >= 1_GB)
        return Util::Format("%.2f GB", bytes / double(1_GB));
    if (bytes >= 1_MB)
        return Util::Format("%.2f MB", bytes / double(1_MB));
    if (bytes >= 1_KB)
        return Util::Format("%.2f KB", bytes / double(1_KB));
    return Util::Format("%llu B", (unsigned long long) bytes);
}

//------------------------------------------------------------------------------
/**
*/
MemoryProfilerPanel::MemoryProfilerPanel() :
    pauseProfiling(false),
    sampled(false),
    sample(MemoryProfile::Sample()),
    prevTotalAllocated(0),
    prevTotalPauseMs(0.0),
    prevCollections(0),
    frameAllocated(0),
    framePauseMs(0.0),
    collectionsThisFrame(0),
    heapBudgetMb(64.0f),
    frameAllocBudgetKb(16.0f)
{
    // The name is one word, because the console addresses a panel by name and a name with a space cannot
    // be passed to it
    this->name = "c#memory";
}

//------------------------------------------------------------------------------
/**
*/
MemoryProfilerPanel::~MemoryProfilerPanel()
{
    // empty
}

//------------------------------------------------------------------------------
/**
    The collect is registered as a command, so the console and the toolbar run the same one the panel's
    button does.
*/
bool
MemoryProfilerPanel::OnSetup()
{
    this->core->GetCommands().Register("gc", "run a full collection on the managed heap",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<MemoryProfilerPanel, &MemoryProfilerPanel::CommandCollect>(this));

    return true;
}

//------------------------------------------------------------------------------
/**
    The sample is read here rather than in Draw, because BeginWindow is called for every open panel
    whether or not its contents are drawn. A panel docked behind another tab keeps its history, and a
    spike that happened while it was not showing is still there when it is.
*/
bool
MemoryProfilerPanel::BeginWindow()
{
    if (this->open && !this->pauseProfiling)
        this->ReadSample();

    return EditorPanel::BeginWindow();
}

//------------------------------------------------------------------------------
/**
    The runtime is read once per frame. What a frame allocated, collected and paused for is worked out
    here by comparing the read with the one before it, because the runtime only answers with the totals
    since it started.
*/
void
MemoryProfilerPanel::ReadSample()
{
    MemoryProfile::Sample read;
    if (!Scripting::MemoryProfile::Read(read))
        return;

    if (!this->sampled)
    {
        this->sampled = true;
        this->prevTotalAllocated = (uint64_t) read.totalAllocated;
        this->prevTotalPauseMs = read.totalPauseMs;

        int collections = 0;
        for (IndexT i = 0; i < MemoryProfile::NumGenerations; i++)
            collections += read.genCollections[i];
        this->prevCollections = collections;
    }

    this->sample = read;

    this->frameAllocated = (uint64_t) read.totalAllocated - this->prevTotalAllocated;
    this->prevTotalAllocated = (uint64_t) read.totalAllocated;

    this->framePauseMs = read.totalPauseMs - this->prevTotalPauseMs;
    this->prevTotalPauseMs = read.totalPauseMs;

    int collections = 0;
    for (IndexT i = 0; i < MemoryProfile::NumGenerations; i++)
        collections += read.genCollections[i];
    this->collectionsThisFrame = collections - this->prevCollections;
    this->prevCollections = collections;

    this->Append(this->allocatedHistory, (float) read.totalAllocated);
    this->Append(this->frameAllocHistory, (float) this->frameAllocated);
    this->Append(this->pauseHistory, (float) this->framePauseMs);

    this->collectionHistory.Append(this->collectionsThisFrame > 0 ? read.lastCollectedGeneration : -1);
    if (this->collectionHistory.Size() > MaxHistory)
        this->collectionHistory.EraseFront();
}

//------------------------------------------------------------------------------
/**
*/
void
MemoryProfilerPanel::Append(Util::Array<float>& history, float value)
{
    history.Append(value);
    if (history.Size() > MaxHistory)
        history.EraseFront();
}

//------------------------------------------------------------------------------
/**
    One graph. The frames the collector ran in are drawn as marks inside it, so a spike and the collection
    that followed it read as one event.

    The name is drawn above the graph rather than passed to the plot, because ImGui draws a plot's label to
    the right of the frame, and the graph fills the width of the window, so there is no room for it. What
    the plot gets is the id alone, which is what keeps the graphs apart.

    The marks have to be placed inside the inset ImGui puts on the plot, not inside the size the plot was
    given, because the values are drawn in the inset.
*/
void
MemoryProfilerPanel::DrawGraph(const char* label, const char* id, const Util::Array<float>& values, const ImVec4& color, bool asBars, const Util::String& overlay)
{
    if (values.IsEmpty())
        return;

    // The label is drawn in the graph's own color, so the row above reads as belonging to the graph under it
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();

    const ImGuiStyle& style = ImGui::GetStyle();
    float width = ImGui::GetContentRegionAvail().x;

    ImVec2 origin = ImGui::GetCursorScreenPos();

    ImGui::PushStyleColor(asBars ? ImGuiCol_PlotHistogram : ImGuiCol_PlotLines, color);
    if (asBars)
        ImGui::PlotHistogram(id, &values[0], values.Size(), 0, overlay.AsCharPtr(), FLT_MAX, FLT_MAX,
            ImVec2(width, GraphHeight));
    else
        ImGui::PlotLines(id, &values[0], values.Size(), 0, overlay.AsCharPtr(), FLT_MAX, FLT_MAX,
            ImVec2(width, GraphHeight));
    ImGui::PopStyleColor();

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 innerMin = ImVec2(origin.x + style.FramePadding.x, origin.y + style.FramePadding.y);
    ImVec2 innerMax = ImVec2(origin.x + width - style.FramePadding.x, origin.y + GraphHeight - style.FramePadding.y);

    SizeT count = Math::min(values.Size(), this->collectionHistory.Size());
    for (SizeT i = 0; i < count; i++)
    {
        int gen = this->collectionHistory[i];
        if (gen < 0 || gen >= (int) MemoryProfile::NumGenerations)
            continue;

        float t = (float(i) + 0.5f) / float(count);
        float x = innerMin.x + (innerMax.x - innerMin.x) * t;
        drawList->AddLine(ImVec2(x, innerMin.y), ImVec2(x, innerMax.y),
            ImGui::ColorConvertFloat4ToU32(MarkColors[gen]), 1.0f);
    }
}

//------------------------------------------------------------------------------
/**
    A value against a budget, drawn the way the base profiler draws its budgets.
*/
void
MemoryProfilerPanel::DrawBar(const char* label, uint64_t value, uint64_t budget)
{
    ImGui::LabelText(label, "%s of %s", FormatBytes(value).AsCharPtr(), FormatBytes(budget).AsCharPtr());

    float weight = budget > 0 ? float(value / double(budget)) : 0.0f;
    weight = Math::clamp(weight, 0.0f, 1.0f);

    Math::vec4 green(0, 1, 0, 1);
    Math::vec4 red(1, 0, 0, 1);
    Math::vec4 color = Math::lerp(green, red, Math::sqrt(weight));

    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(color.x, color.y, color.z, color.w));
    ImGui::ProgressBar(weight);
    ImGui::PopStyleColor();
}

//------------------------------------------------------------------------------
/**
    One row per generation the runtime reports. The bar is the generation's share of the heap, which is
    what makes a generation that keeps growing read as a leak rather than as a big heap.

    The runtime counts collections per generation, and the large and pinned heaps are collected with gen2,
    so a row past the three counts has no count of its own.
*/
void
MemoryProfilerPanel::DrawGenerations()
{
    const MemoryProfile::Sample& s = this->sample;

    for (IndexT i = 0; i < MemoryProfile::NumGenerations; i++)
    {
        Util::String label = Util::String(GenerationNames[i]);
        if (s.genCollections[i] > 0)
            label.Append(Util::Format(" (%d collections)", s.genCollections[i]));

        this->DrawBar(label.AsCharPtr(), (uint64_t) s.genSize[i], Math::max<uint64_t>((uint64_t) s.heapSize, 1ULL));
    }
}

//------------------------------------------------------------------------------
/**
*/
void
MemoryProfilerPanel::CommandCollect(const Util::Array<Util::String>& args)
{
    (void) args;
    Scripting::MemoryProfile::Collect();
}

//------------------------------------------------------------------------------
/**
*/
void
MemoryProfilerPanel::Draw()
{
    ImGui::Checkbox("Pause", &this->pauseProfiling);

    if (!Scripting::MemoryProfile::IsRegistered())
    {
        ImGui::Text("The managed runtime is not loaded");
        return;
    }

    if (ImGui::Button("Collect"))
        this->core->ExecuteCommand("gc");

    if (!this->sampled)
    {
        ImGui::Text("Nothing read yet");
        return;
    }

    const MemoryProfile::Sample& s = this->sample;

    uint64_t average = 0;
    for (IndexT i = 0; i < this->frameAllocHistory.Size(); i++)
        average += (uint64_t) this->frameAllocHistory[i];
    if (!this->frameAllocHistory.IsEmpty())
        average /= (uint64_t) this->frameAllocHistory.Size();

    ImGui::Text("Total allocated: %s", FormatBytes((uint64_t) s.totalAllocated).AsCharPtr());
    ImGui::Text("This frame: %s", FormatBytes(this->frameAllocated).AsCharPtr());
    ImGui::Text("Average per frame: %s", FormatBytes(average).AsCharPtr());
    ImGui::Text("Live heap: %s", FormatBytes((uint64_t) s.heapSize).AsCharPtr());

    this->DrawGraph("Total allocated", "###memgraph_total", this->allocatedHistory, AllocatedColor, false,
        FormatBytes((uint64_t) s.totalAllocated));
    this->DrawGraph("Allocated per frame", "###memgraph_frame", this->frameAllocHistory, FrameAllocColor, true,
        FormatBytes(this->frameAllocated));
    this->DrawGraph("GC pause per frame", "###memgraph_pause", this->pauseHistory, PauseColor, true,
        Util::Format("%.2f ms", this->framePauseMs));

    ImGui::Separator();

    // The runtime has no budgets of its own, so these two are the panel's. The memory load bar is drawn
    // against the only budget the runtime does have: the memory it has available
    ImGui::InputFloat("Heap budget", &this->heapBudgetMb, 1.0f, 10.0f, "%.1f MB");
    ImGui::InputFloat("Per frame budget", &this->frameAllocBudgetKb, 1.0f, 10.0f, "%.1f KB");

    this->DrawBar("Live heap", (uint64_t) s.heapSize, (uint64_t) (this->heapBudgetMb * 1_MB));
    this->DrawBar("Allocated this frame", this->frameAllocated, (uint64_t) (this->frameAllocBudgetKb * 1_KB));
    this->DrawBar("Memory load", (uint64_t) s.memoryLoad, (uint64_t) s.memoryThreshold);
    this->DrawBar("Fragmentation", (uint64_t) s.fragmented, Math::max<uint64_t>((uint64_t) s.heapSize, 1ULL));

    ImGui::Separator();

    this->DrawGenerations();

    ImGui::Separator();

    // The last collection. The runtime reports one at a time, so this is the one it last ran, and a
    // runtime that has not collected yet answers with nothing
    ImGui::Text("Last collection: %s, %d pauses, longest %d ms",
        GenerationNames[Math::min(s.lastCollectedGeneration, (int) MemoryProfile::NumGenerations - 1)],
        s.pauseCount, s.maxPauseMs);
    ImGui::Text("Pause time: %.2f%% of the run", s.pauseTimePercentage);
    ImGui::Text("Pinned objects: %d. Finalization pending: %d",
        (int) s.pinnedObjects, (int) s.finalizationPending);
    ImGui::Text("Concurrent: %s. Compacted: %s", s.concurrent ? "yes" : "no", s.compacted ? "yes" : "no");
}

} // namespace Scripting
#endif // WITH_NEBULA_EDITOR
//------------------------------------------------------------------------------
