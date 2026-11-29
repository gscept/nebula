#pragma once
//------------------------------------------------------------------------------
/**
    @class Scripting::MemoryProfile

    The managed runtime's memory state, as this side can read it. The runtime keeps the numbers and this
    only asks for them, so nothing here is remembered between frames.

    The field order is the layout both sides write and read. The eight byte fields before the four byte
    ones are what make the sample 192 bytes on both sides without padding, the same reason
    TimeManager's snapshot is laid out that way. The managed side mirrors it in
    NebulaEngine/engine/MemoryProfile.cs, and the size is checked in nsharp/memoryprofile.cc.

    The generations are the ones the runtime reports. The last two are the large object heap and the
    pinned object heap, which are collected with gen2 rather than on a count of their own, so the sizes
    go to five while the counts a panel would read stop at three.

    @see Scripting::ScriptFeatureUnit
    @see Scripting::MemoryProfilerPanel
    @see Nebula.Game.MemoryProfile

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "ids/id.h"
#include "assemblyid.h"

namespace Scripting
{

class NSharpServer;

//------------------------------------------------------------------------------
/**
*/
class MemoryProfile
{
public:
    /// the generations the runtime reports. The last two are the large and the pinned object heaps
    static const IndexT NumGenerations = 5;

    /// one read of the managed heap. The values are the runtime's own, not this side's
    struct Sample
    {
        int64_t totalAllocated;             // bytes allocated since the runtime started
        int64_t heapSize;                   // heap size as the last collection reported it
        int64_t fragmented;                 // fragmentation as the last collection reported it
        int64_t memoryLoad;                 // physical memory load
        int64_t memoryThreshold;            // the memory the runtime has available, which is the bar budget
        int64_t genSize[5];                 // each generation's size after the last collection
        int64_t genFrag[5];                 // each generation's fragmentation after the last collection
        double pauseTimePercentage;         // the running pause time percentage
        double totalPauseMs;                // the pause time since the runtime started
        int64_t pinnedObjects;
        int64_t finalizationPending;

        int32_t genCollections[5];          // collections per generation since the runtime started
        int32_t lastCollectedGeneration;
        int32_t compacted;
        int32_t concurrent;
        int32_t pauseCount;                 // the pauses the last collection took
        int32_t maxPauseMs;                 // the longest of those
    };

    /// resolve the managed entry points. Called by the feature unit at activation
    static void Register(Scripting::NSharpServer* server, Scripting::AssemblyId assemblyId);

    /// drop the resolved entry points. The server closes, and the pointers go stale with it
    static void Clear();

    /// true when the runtime is loaded and the entry point was found
    static bool IsRegistered();

    /// read the runtime's memory state. Returns false when there is nothing to read
    static bool Read(Sample& out);

    /// run a full collection on the managed heap
    static void Collect();

private:
    static void* readSample;
    static void* collect;
};

} // namespace Scripting
//------------------------------------------------------------------------------
