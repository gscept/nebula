#pragma once
//------------------------------------------------------------------------------
/**
    Profiling interface

    @copyright
    (C) 2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "timing/time.h"
#include "timing/timer.h"
#include "util/stack.h"
#include "util/dictionary.h"
#include "util/stringatom.h"
#include "util/tupleutility.h"
#include "threading/thread.h"
#include "threading/criticalsection.h"
#include <atomic>

//------------------------------------------------------------------------------
/**
    Listing a bunch of marker names here for consistency:
    Graphics - All generic graphics/compute stuff
    Wait - When the engine is just waiting for a sync, GPU or CPU (these 
*/
//------------------------------------------------------------------------------

// use these macros to insert markers
#if NEBULA_ENABLE_PROFILING
#define N_SCOPE(name, cat)              Profiling::ProfilingScopeLock __##name##cat##scope__(#name, #cat, __FILE__, __LINE__);
#define N_SCOPE_DYN(str, cat)           Profiling::ProfilingScopeLock __dynscope##cat##__(str, #cat, __FILE__, __LINE__);
#define N_SCOPE_ACCUM(name, cat)        Profiling::ProfilingScopeLock __##name##cat##scope__(#name, #cat, __FILE__, __LINE__, true);
#define N_SCOPE_DYN_ACCUM(name, cat)    Profiling::ProfilingScopeLock __##name##cat##scope__(#name, #cat, __FILE__, __LINE__, true);
#define N_MARKER_BEGIN(name, cat)       { Profiling::ProfilingScope __##name##cat##scope__ = {#name, #cat, __FILE__, __LINE__, false}; Profiling::ProfilingPushScope(__##name##cat##scope__); }
#define N_MARKER_DYN_BEGIN(str, cat)    { Profiling::ProfilingScope __dynmarker##cat##__ = {str, #cat, __FILE__, __LINE__, false}; Profiling::ProfilingPushScope(__dynmarker##cat##__); }
#define N_MARKER_END()                  { Profiling::ProfilingPopScope(); }
#define N_COUNTER_INCR(name, value)     Profiling::ProfilingIncreaseCounter(name, value);
#define N_COUNTER_DECR(name, value)     Profiling::ProfilingDecreaseCounter(name, value);
#define N_BUDGET_COUNTER_SETUP(name, budget) Profiling::ProfilingSetupBudgetCounter(name, budget);
#define N_BUDGET_COUNTER_INCR(name, value) Profiling::ProfilingBudgetIncreaseCounter(name, value);
#define N_BUDGET_COUNTER_DECR(name, value) Profiling::ProfilingBudgetDecreaseCounter(name, value);
#define N_BUDGET_COUNTER_RESET(name) Profiling::ProfilingBudgetResetCounter(name);
#else
#define N_SCOPE(name, cat)
#define N_SCOPE_DYN(str, cat)
#define N_SCOPE_ACCUM(name, cat)
#define N_SCOPE_DYN_ACCUM(name, cat)
#define N_MARKER_BEGIN(name, cat)
#define N_MARKER_DYN_BEGIN(str, cat)
#define N_MARKER_END()
#define N_COUNTER_INCR(name, value)
#define N_COUNTER_DECR(name, value)
#define N_BUDGET_COUNTER_SETUP(name, budget)
#define N_BUDGET_COUNTER_INCR(name, value)
#define N_BUDGET_COUNTER_DECR(name, value)
#define N_BUDGET_COUNTER_RESET(name)
#endif
// also without profiling, code keeps the names of counters around
#define N_DECLARE_COUNTER(name, label)  [[maybe_unused]] static const char* name = #label;

namespace Profiling
{

struct ProfilingScope;
struct ProfilingContext;

/// push scope to scope stack
void ProfilingPushScope(const ProfilingScope& scope);
/// pop scope from scope stack
void ProfilingPopScope();
/// pushes an 'end of frame' marker, only available on the main thread
void ProfilingNewFrame();
/// turn the recording of scopes on or off, takes effect at the next ProfilingNewFrame. Off, a scope costs one read
void ProfilingSetEnabled(bool enabled);
/// get current frametime
Timing::Time ProfilingGetTime();

/// register a new thread for the profiling
void ProfilingRegisterThread(int priority = 0);

/// get all top level scopes based on thread, only run when you know the thread is finished
const Util::Array<ProfilingScope>& ProfilingGetScopes(Threading::ThreadId thread);
/// get all profiling contexts
const Util::Array<ProfilingContext>& ProfilingGetContexts();
/// clear all scopes
void ProfilingClear();

extern Util::Array<ProfilingContext> profilingContexts;
extern Util::Array<Threading::CriticalSection*> contextMutexes;
extern Util::Dictionary<Util::StringAtom, Util::Array<ProfilingScope>> scopesByCategory;
extern Threading::CriticalSection categoryLock;

/// true while scopes are recorded, changed by ProfilingNewFrame, see ProfilingSetEnabled
extern std::atomic<bool> profilingEnabled;

/// atomic counter used to give each thread a unique id
extern Threading::Interlocked::AtomicCounter ProfilingContextCounter;

/// increment profiling counter
void ProfilingIncreaseCounter(const char* id, uint64_t value);
/// decrement profiling counter
void ProfilingDecreaseCounter(const char* id, uint64_t value);
/// return table of counters
const Util::Dictionary<const char*, uint64_t>& ProfilingGetCounters();

/// Setup a profiling budget counter
void ProfilingSetupBudgetCounter(const char* id, uint64_t budget);
/// Increment budget counter
void ProfilingBudgetIncreaseCounter(const char* id, uint64_t value);
/// Decrement budget counter
void ProfilingBudgetDecreaseCounter(const char* id, uint64_t value);
/// Reset budget counter
void ProfilingBudgetResetCounter(const char* id);
/// Return set of budget counters
const Util::Dictionary<const char*, Util::Pair<uint64_t, uint64_t>>& ProfilingGetBudgetCounters();

extern Threading::CriticalSection counterLock;
extern Util::Dictionary<const char*, Util::Pair<uint64_t, uint64_t>> budgetCounters;
extern Util::Dictionary<const char*, uint64_t> counters;

struct ProfilingScope
{
    /// default constructor
    ProfilingScope()
        : name(nullptr)
        , category(nullptr)
        , file(nullptr)
        , line(-1)
        , accum(false)
        , start(0)
        , duration(0)
    {};

    /// constructor
    ProfilingScope(const char* name, Util::StringAtom category, const char* file, int line, bool accum)
        : name(name)
        , category(category)
        , file(file)
        , line(line)
        , accum(accum)
        , start(0)
        , duration(0)        
    {};

    const char* name;
    Util::StringAtom category;
    const char* file;
    int line;
    bool accum;

    Timing::Time start;
    Timing::Time duration;
    Util::Array<ProfilingScope> children;
};

/// convenience class used to automatically push and pop scopes
struct ProfilingScopeLock
{
    /// constructor
    ProfilingScopeLock(const char* name, const char* category, const char* file, int line, bool accum = false)
        : pushed(profilingEnabled.load(std::memory_order_relaxed))
    {
        if (this->pushed)
        {
            this->scope.name = name;
            this->scope.category = category;
            this->scope.file = file;
            this->scope.line = line;
            this->scope.accum = accum;
            ProfilingPushScope(this->scope);
        }
    }

    /// destructor
    ~ProfilingScopeLock()
    {
        if (this->pushed)
        {
            ProfilingPopScope();
        }
    }
    ProfilingScope scope;
    /// recording can be turned off while a job has its scope open, so the lock remembers what it did
    bool pushed;
};

/// thread context of profiling
struct ProfilingContext
{
    ProfilingContext(int priority = 0)
        : threadName(Threading::Thread::GetMyThreadName())
        , threadId(Threading::Thread::GetMyThreadId())
        , priority(priority)
    {};
    Util::Stack<ProfilingScope> scopes;
    Util::Array<ProfilingScope> topLevelScopes;

    Timing::Timer timer;
    Timing::Time start;
    Util::StringAtom threadName;
    Threading::ThreadId threadId;
    int priority = 0;
};

} // namespace Profiling
