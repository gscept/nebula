using System;
using System.Runtime.InteropServices;

namespace Nebula
{
    /// <summary>
    /// The managed memory contract the editor's c# memory panel reads.
    /// </summary>
    /// <remarks>
    /// <para>
    /// This side only answers with cumulative numbers. The panel keeps the history and computes the per frame
    /// deltas itself, so nothing here has to remember what it said last frame, and a hot reload does not take
    /// a history with it.
    /// </para>
    /// <para>
    /// Read allocates nothing on a frame where nothing was collected. The running total is read precise: read
    /// approximate, the runtime publishes it in allocation quanta of about 8 KB rather than per allocation, so
    /// a steady few hundred bytes a frame shows as nothing for ten frames and then as one jump, which reads as
    /// a spike that never happened. The per generation numbers come from the snapshot of the last collection,
    /// and the only API that answers with them is GC.GetGCMemoryInfo, which allocates about 288 bytes per call
    /// because the spans it hands back are arrays the runtime makes for the call. That call is made only on the
    /// frame a collection happened, which is the only frame those numbers change.
    /// </para>
    /// <para>
    /// Sample is the layout contract between the two sides and is copied to an unmanaged buffer, so it has to
    /// stay blittable, sequential and free of reference fields. Keep the 8 byte fields before the 4 byte fields
    /// so both sides agree on the offsets. The C++ mirror asserts its size in nsharp/memoryprofile.cc.
    /// </para>
    /// </remarks>
    public static class MemoryProfile
    {
        /// <summary>
        /// One snapshot of the managed GC state. Mirrored by Scripting::MemoryProfile::Sample in C++.
        /// </summary>
        [StructLayout(LayoutKind.Sequential)]
        public unsafe struct Sample
        {
            public long totalAllocated;                 // cumulative bytes allocated by the process
            public long heapSize;                       // bytes live on the managed heap now
            public long fragmented;                     // fragmentation as the last collection reported it
            public long memoryLoad;                     // physical memory load as the last collection measured it
            public long memoryThreshold;                // the memory available to the runtime, the panel's bar budget
            public fixed long genSize[5];              // generation size after the last collection (Gen0..Gen2, LOH, POH)
            public fixed long genFrag[5];              // generation fragmentation after the last collection
            public double pauseTimePercentage;         // the running pause time percentage
            public double totalPauseMs;                // cumulative pause time. The panel reads this as a delta per frame
            public long pinnedObjects;                 // as the last collection reported it
            public long finalizationPending;           // as the last collection reported it

            public fixed int genCount[5];              // cumulative collection counts per generation
            public int collectionGeneration;           // generation the last collection ran on
            public int compacted;
            public int concurrent;
            public int pauseCount;                     // pauses the last collection took
            public int maxPauseMs;                     // the longest of those

            // The generations the runtime reports: Gen0, Gen1, Gen2, LOH and POH. This is MaxGeneration + 1,
            // and the panel names the rows by it
            public const int Generations = 5;
        }

        // The snapshot as of the last collection. It is kept here so a read between collections answers with
        // what the runtime measured at that collection, without calling the API that allocates for the call
        private static Sample snapshot;
        private static int snapshotCollections;
        private static bool snapshotRead;

        /// <summary>
        /// Write a sample into an unmanaged buffer that is at least sizeof(Sample) bytes large.
        /// </summary>
        public static unsafe void Read(IntPtr outBuffer)
        {
            if (outBuffer == IntPtr.Zero)
            {
                return;
            }

            int collections = 0;
            for (int i = 0; i < Sample.Generations; i++)
            {
                collections += GC.CollectionCount(i);
            }

            if (!snapshotRead || collections != snapshotCollections)
            {
                ReadSnapshot();
                snapshotCollections = collections;
                snapshotRead = true;
            }

            // These are the answers the runtime gives without allocating for the call
            snapshot.totalAllocated = GC.GetTotalAllocatedBytes(true);
            snapshot.heapSize = GC.GetTotalMemory(false);
            snapshot.totalPauseMs = GC.GetTotalPauseDuration().TotalMilliseconds;

            int counted = GC.MaxGeneration;
            for (int i = 0; i < Sample.Generations; i++)
            {
                snapshot.genCount[i] = i <= counted ? GC.CollectionCount(i) : 0;
            }

            *(Sample*)outBuffer = snapshot;
        }

        /// <summary>
        /// Read the runtime's snapshot of its last collection. Called only on the frame a collection happened,
        /// because every field it answers with is what that collection measured.
        /// </summary>
        private static unsafe void ReadSnapshot()
        {
            GCMemoryInfo info = GC.GetGCMemoryInfo();

            snapshot.fragmented = info.FragmentedBytes;
            snapshot.memoryLoad = info.MemoryLoadBytes;
            snapshot.memoryThreshold = info.TotalAvailableMemoryBytes;
            snapshot.pinnedObjects = info.PinnedObjectsCount;
            snapshot.finalizationPending = info.FinalizationPendingCount;
            snapshot.pauseTimePercentage = info.PauseTimePercentage;

            int reported = info.GenerationInfo.Length;
            for (int i = 0; i < Sample.Generations; i++)
            {
                GCGenerationInfo gen = i < reported ? info.GenerationInfo[i] : new GCGenerationInfo();
                snapshot.genSize[i] = gen.SizeAfterBytes;
                snapshot.genFrag[i] = gen.FragmentationAfterBytes;
            }

            snapshot.collectionGeneration = info.Generation;
            snapshot.compacted = info.Compacted ? 1 : 0;
            snapshot.concurrent = info.Concurrent ? 1 : 0;

            int pauses = info.PauseDurations.Length;
            int longest = 0;
            for (int i = 0; i < pauses; i++)
            {
                int ms = (int)info.PauseDurations[i].TotalMilliseconds;
                if (ms > longest)
                {
                    longest = ms;
                }
            }
            snapshot.pauseCount = pauses;
            snapshot.maxPauseMs = longest;
        }

        /// <summary>
        /// Run a full blocking collection. Called by the panel, which is the only side that asks for one.
        /// </summary>
        public static void Collect()
        {
            GC.Collect();
            GC.WaitForPendingFinalizers();
            GC.Collect();
        }
    }
}
