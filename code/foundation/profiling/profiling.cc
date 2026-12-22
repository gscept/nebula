//------------------------------------------------------------------------------
//  profiling.cc
//  (C) 2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "profiling/profiling.h"

namespace Profiling
{

Util::Array<ProfilingContext> profilingContexts;
Util::Array<ProfilingContext> profilingContextsLastFrame;
Util::Array<Threading::CriticalSection*> contextMutexes;
Util::Dictionary<Util::StringAtom, Util::Array<ProfilingScope>> scopesByCategory;
Threading::CriticalSection categoryLock;
Threading::Interlocked::AtomicCounter ProfilingContextCounter = 0;
thread_local IndexT ProfilingContextIndex = InvalidIndex;
std::atomic<bool> profilingEnabled = true;
static bool profilingEnabledNextFrame = true;

//------------------------------------------------------------------------------
/**
*/
void 
ProfilingPushScope(const ProfilingScope& scope)
{   
    // markers come here without a scope lock, so they are turned off here
    if (!profilingEnabled.load(std::memory_order_relaxed))
    {
        return;
    }

    n_assert(ProfilingContextIndex != InvalidIndex);
    contextMutexes[ProfilingContextIndex]->Enter();

    // get thread context
    ProfilingContext& ctx = profilingContexts[ProfilingContextIndex];

    ctx.scopes.Push(scope);
    ctx.scopes.Peek().start = ctx.timer.GetTime();
}

//------------------------------------------------------------------------------
/**
*/
void
ProfilingPopScope()
{
    n_assert(ProfilingContextIndex != InvalidIndex);

    // get thread context
    ProfilingContext& ctx = profilingContexts[ProfilingContextIndex];

    // the marker that ends here was skipped when it began
    if (ctx.scopes.IsEmpty())
    {
        return;
    }
    ProfilingScope scope = ctx.scopes.Pop();
    
    // add to category lookup
    scope.duration = ctx.timer.GetTime() - scope.start;

    // add to top level scopes if stack is empty
    if (ctx.scopes.IsEmpty())
    {
        if (scope.accum)
        {
            if (!ctx.topLevelScopes.IsEmpty())
            {
                ProfilingScope& parent = ctx.topLevelScopes.Back();
                if (parent.name == scope.name)
                    parent.duration += scope.duration;
                else
                    ctx.topLevelScopes.Append(scope);
            }
            else
                ctx.topLevelScopes.Append(scope);
        }
        else
            ctx.topLevelScopes.Append(scope);
    }
    else
    {
        // add as child scope
        ProfilingScope& parent = ctx.scopes.Peek();
        if (scope.accum && parent.name == scope.name)
            parent.duration += scope.duration;
        else
            parent.children.Append(scope);
    }
    contextMutexes[ProfilingContextIndex]->Leave();
}

//------------------------------------------------------------------------------
/**
*/
void
ProfilingNewFrame()
{
    // get thread context
    //ProfilingContext& ctx = profilingContexts[ProfilingContextIndex];
    //n_assert(ctx.threadName == "MainThread");

    for (IndexT i = 0; i < profilingContexts.Size(); i++)
    {
        Threading::CriticalScope lock(contextMutexes[i]);
        profilingContextsLastFrame[i] = profilingContexts[i];
        n_assert(profilingContexts[i].scopes.IsEmpty());
        profilingContexts[i].topLevelScopes.Clear();
        profilingContexts[i].timer.Reset();
    }
    profilingEnabled.store(profilingEnabledNextFrame, std::memory_order_relaxed);
}

//------------------------------------------------------------------------------
/**
    The switch happens between two frames, where the main thread has no scope open.
*/
void
ProfilingSetEnabled(bool enabled)
{
    profilingEnabledNextFrame = enabled;
}

//------------------------------------------------------------------------------
/**
*/
Timing::Time 
ProfilingGetTime()
{
    // get current context and return time
    ProfilingContext& ctx = profilingContexts[ProfilingContextIndex];
    return ctx.timer.GetTime();
}

//------------------------------------------------------------------------------
/**
*/
void 
ProfilingRegisterThread(int priority)
{
    // make sure we don't add contexts simulatenously
    Threading::CriticalScope lock(&categoryLock);
    ProfilingContextIndex = ProfilingContextCounter.Add(1);
    profilingContexts.Append(ProfilingContext(priority));
    profilingContextsLastFrame.Append(ProfilingContext());
    profilingContexts.Back().timer.Start();
    contextMutexes.Append(new Threading::CriticalSection);
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<ProfilingScope>&
ProfilingGetScopes(Threading::ThreadId thread)
{
#if NEBULA_DEBUG
    n_assert(profilingContextsLastFrame[thread].topLevelScopes.IsEmpty());
#endif
    Threading::CriticalScope lock(&categoryLock);
    return profilingContextsLastFrame[thread].topLevelScopes;
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<ProfilingContext>&
ProfilingGetContexts()
{
    return profilingContextsLastFrame;
}

//------------------------------------------------------------------------------
/**
*/
void 
ProfilingClear()
{
    for (IndexT i = 0; i < profilingContexts.Size(); i++)
    {
        n_assert(profilingContexts[i].scopes.Size() == 0);
        profilingContexts[i].topLevelScopes.Reset();
    }
}

Threading::CriticalSection counterLock;
Util::Dictionary<const char*, uint64_t> counters;
Util::Dictionary<const char*, Util::Pair<uint64_t, uint64_t>> budgetCounters;

//------------------------------------------------------------------------------
/**
*/
void 
ProfilingIncreaseCounter(const char* id, uint64_t value)
{
    counterLock.Enter();
    IndexT idx = counters.FindIndex(id);
    if (idx == InvalidIndex)
        counters.Add(id, value);
    else
    {
        counters.ValueAtIndex(idx) += value;
    }
    counterLock.Leave();
}

//------------------------------------------------------------------------------
/**
*/
void 
ProfilingDecreaseCounter(const char* id, uint64_t value)
{
    counterLock.Enter();
    IndexT idx = counters.FindIndex(id);
    n_assert(idx != InvalidIndex);
    counters.ValueAtIndex(idx) -= value;
    counterLock.Leave();
}

//------------------------------------------------------------------------------
/**
*/
const Util::Dictionary<const char*, uint64_t>&
ProfilingGetCounters()
{
    return counters;
}

//------------------------------------------------------------------------------
/**
*/
void
ProfilingSetupBudgetCounter(const char* id, uint64_t budget)
{
    counterLock.Enter();

    // Add budget
    IndexT idx = budgetCounters.FindIndex(id);
    n_assert(idx == InvalidIndex);
    budgetCounters.Add(id, { budget, 0 });

    counterLock.Leave();
}

//------------------------------------------------------------------------------
/**
*/
void
ProfilingBudgetIncreaseCounter(const char* id, uint64_t value)
{
    IndexT idx = budgetCounters.FindIndex(id);
    n_assert(idx != InvalidIndex);
    // jobs count at the same time, a plain add would lose some of it
    Threading::Interlocked::Add((int64_t volatile*)&budgetCounters.ValueAtIndex(idx).second, (int64_t)value);
}

//------------------------------------------------------------------------------
/**
*/
void
ProfilingBudgetDecreaseCounter(const char* id, uint64_t value)
{
    IndexT idx = budgetCounters.FindIndex(id);
    n_assert(idx != InvalidIndex);
    Threading::Interlocked::Add((int64_t volatile*)&budgetCounters.ValueAtIndex(idx).second, -(int64_t)value);
}

//------------------------------------------------------------------------------
/**
*/
void
ProfilingBudgetResetCounter(const char* id)
{
    IndexT idx = budgetCounters.FindIndex(id);
    n_assert(idx != InvalidIndex);

    // Just reset the counter to budget
    budgetCounters.ValueAtIndex(idx).second = 0;
}

//------------------------------------------------------------------------------
/**
*/
const Util::Dictionary<const char*, Util::Pair<uint64_t, uint64_t>>&
ProfilingGetBudgetCounters()
{
    return budgetCounters;
}

} // namespace Profiling
