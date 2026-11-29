//------------------------------------------------------------------------------
//  @file nsharp/memoryprofile.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "memoryprofile.h"
#include "nsharpserver.h"
#include "coreclr_delegates.h"

namespace Scripting
{

// The managed entry points, as the delegate pointers the server answers with. The signatures have to
// match the [UnmanagedCallersOnly] methods in NebulaEngine.AppEntry exactly.
typedef void(CORECLR_DELEGATE_CALLTYPE* ReadMemorySampleFn)(void*);
typedef void(CORECLR_DELEGATE_CALLTYPE* CollectManagedGarbageFn)();

void* MemoryProfile::readSample = nullptr;
void* MemoryProfile::collect = nullptr;

// The layout is the contract between the two sides, so the size is checked here rather than left to
// both sides agreeing on it. The managed side declares the same size in NebulaEngine/engine/MemoryProfile.cs.
static_assert(sizeof(MemoryProfile::Sample) == 192, "The managed memory sample is 192 bytes");

//------------------------------------------------------------------------------
/**
    The feature unit resolves the entry points here, which is the same point at which it resolves the
    ones the frame flush runs through. A run with no plugin leaves them null, and the panel then has
    nothing to read.
*/
void
MemoryProfile::Register(Scripting::NSharpServer* server, Scripting::AssemblyId assemblyId)
{
    if (server == nullptr || assemblyId == Scripting::AssemblyId::Invalid())
        return;

    MemoryProfile::readSample =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::ReadMemorySample()");
    MemoryProfile::collect =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::CollectManagedGarbage()");
}

//------------------------------------------------------------------------------
/**
    The server closes and the pointers it answered with go stale with it, so this is what the feature
    unit calls when it deactivates. A reload registers again.
*/
void
MemoryProfile::Clear()
{
    MemoryProfile::readSample = nullptr;
    MemoryProfile::collect = nullptr;
}

//------------------------------------------------------------------------------
/**
*/
bool
MemoryProfile::IsRegistered()
{
    return MemoryProfile::readSample != nullptr;
}

//------------------------------------------------------------------------------
/**
    The buffer is this side's, so the managed side only writes into it. A read that fails leaves the
    sample zeroed, which is what keeps the panel from drawing numbers that were never read.
*/
bool
MemoryProfile::Read(Sample& out)
{
    if (MemoryProfile::readSample == nullptr)
        return false;

    out = MemoryProfile::Sample();
    ((ReadMemorySampleFn)MemoryProfile::readSample)(&out);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
MemoryProfile::Collect()
{
    if (MemoryProfile::collect == nullptr)
        return;

    ((CollectManagedGarbageFn)MemoryProfile::collect)();
}

} // namespace Scripting
//------------------------------------------------------------------------------
