//------------------------------------------------------------------------------
//  refcounted.cc
//  (C) 2006 RadonLabs GmbH
//  (C) 2013-2020 Individual contributors, see AUTHORS file (C) 2002 RadonLabs GmbH
//------------------------------------------------------------------------------

#include "core/refcounted.h"

namespace Core
{
__ImplementRootClass(Core::RefCounted, 'REFC');

#if NEBULA_DEBUG
using namespace Util;

// allocated on the heap and never freed, on purpose: RefCounted objects can be released by the
// static destructors that run after main (static registries holding Ptr<...> are common in
// editor builds), and their teardown uses this bookkeeping. Destructing these statics in an
// order the linker decides would pull the mutex out from under them. The process exit reclaims
// the memory, and leak reporting has long finished by then
Threading::CriticalSection& RefCounted::criticalSection = *new Threading::CriticalSection();
ThreadLocal bool RefCounted::isInCreate = false;
RefCountedList& RefCounted::list = *new RefCountedList();

//------------------------------------------------------------------------------
/**
    Add the object to the debug list. The critical section is only held for the
    duration of the list operation, never across the constructor, which keeps the
    refcounting lock the innermost lock.
*/
void
RefCounted::RegisterInDebugList()
{
    criticalSection.Enter();
    this->listIterator = list.AddBack(this);
    criticalSection.Leave();
}
#endif

//------------------------------------------------------------------------------
/**
*/
RefCounted::~RefCounted()
{
    n_assert(0 == this->refCount);
    #if NEBULA_DEBUG
        n_assert(!this->destroyed);
        n_assert(this->listIterator != nullptr);
        criticalSection.Enter();
        list.Remove(this->listIterator);
        criticalSection.Leave();
        this->listIterator = nullptr;
        this->destroyed = true;
    #endif
}

//------------------------------------------------------------------------------
/**
    This method should be called as the very last before an application 
    exits.
*/
void
RefCounted::DumpRefCountingLeaks()
{
    #if NEBULA_DEBUG
    list.DumpLeaks();    
    #endif
}

//------------------------------------------------------------------------------
/**
    Gather per-class stats.
*/
#if NEBULA_DEBUG
Dictionary<String,RefCounted::Stats>
RefCounted::GetOverallStats()
{
    Dictionary<String,Stats> result;
    criticalSection.Enter();
    // iterate over refcounted list
    RefCountedList::Iterator iter;
    for (iter = list.Begin(); iter != list.End(); iter++)
    {
        RefCounted* cur = *iter;
        if (!result.Contains(cur->GetClassName()))
        {
            Stats newStats;
            newStats.className   = cur->GetClassName();
            newStats.classFourCC = cur->GetClassFourCC();
            newStats.numObjects  = 1;
            newStats.overallRefCount = cur->GetRefCount();
            newStats.instanceSize = cur->GetRtti()->GetInstanceSize();
            result.Add(cur->GetClassName(), newStats);
        }
        else
        {
            Stats& stats = result[cur->GetClassName()];
            stats.numObjects++;
            stats.overallRefCount += cur->GetRefCount();
        }
    }
    criticalSection.Leave();
    return result;
}
#endif

} // namespace Foundation
