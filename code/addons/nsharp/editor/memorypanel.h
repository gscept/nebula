#pragma once
//------------------------------------------------------------------------------
/**
    @class Scripting::MemoryProfilerPanel

    @see Scripting::MemoryProfile
    @see Editor::ProfilerPanel

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#if WITH_NEBULA_EDITOR
#include "foundation/stdneb.h"
#include "imgui.h"
#include "nsharp/memoryprofile.h"
#include "neweditor/core/editorpanel.h"
#include "util/array.h"
#include "util/string.h"

namespace Scripting
{

//------------------------------------------------------------------------------
/**
*/
class MemoryProfilerPanel final : public Editor::EditorPanel
{
    __DeclareClass(MemoryProfilerPanel)
public:
    MemoryProfilerPanel();
    virtual ~MemoryProfilerPanel();

    bool BeginWindow() override;
    void Draw() override;

protected:
    bool OnSetup() override;

private:
    /// read the runtime and add one entry to the histories
    void ReadSample();

    /// add one value to a history and drop the oldest when it is full
    void Append(Util::Array<float>& history, float value);

    /// one graph. The frames the collector ran in are drawn as marks inside it
    void DrawGraph(const char* label, const char* id, const Util::Array<float>& values, const ImVec4& color, bool asBars, const Util::String& overlay);

    /// one bar: a value against a budget
    void DrawBar(const char* label, uint64_t value, uint64_t budget);

    /// the rows for the generations the runtime reports
    void DrawGenerations();

    /// gc - run a full collection on the managed heap
    void CommandCollect(const Util::Array<Util::String>& args);

    bool pauseProfiling;

    /// the last read, for the numbers, and the values the next read is compared against
    bool sampled;
    MemoryProfile::Sample sample;
    uint64_t prevTotalAllocated;
    double prevTotalPauseMs;
    int prevCollections;

    /// what this frame allocated, collected and paused for
    uint64_t frameAllocated;
    double framePauseMs;
    int collectionsThisFrame;

    /// the budgets the bars are drawn against. The runtime has no budgets, so these are the panel's
    float heapBudgetMb;
    float frameAllocBudgetKb;

    /// the histories, oldest at the front
    static const IndexT MaxHistory = 240;
    Util::Array<float> allocatedHistory;
    Util::Array<float> frameAllocHistory;
    Util::Array<float> pauseHistory;
    /// the generation the collector ran in for each frame in the histories. -1 when it did not
    Util::Array<int> collectionHistory;
};

} // namespace Scripting

#endif // WITH_NEBULA_EDITOR
//------------------------------------------------------------------------------
