// Orbis backend for platform.h. Link instead of runtime/platform.cpp.
// No Linux /proc, nice(), SCHED_IDLE or cross-thread CPU-clock assumptions.
#include "platform.h"
#include <pthread.h>
#include <limits.h> // OpenOrbis declares PTHREAD_STACK_MIN here, not pthread.h
#include <sched.h>
#include <cstdio>
#include <limits>
#include <new>
#include "ps4_kit_diag.h"
#include "ps4/title_gate.h"

extern "C" int pthread_getthreadid_np(void);
extern "C" void* mw3_scePthreadSelf(void) __asm__("scePthreadSelf");
extern "C" int mw3_scePthreadSetprio(void*, int) __asm__("scePthreadSetprio");

namespace
{
    uint32_t g_main = 0;
    // Orbis uses strict priorities: smaller is higher (256..767). Background
    // threads must block/yield; lowering priority is not a fairness mechanism.
    void Priority(int value)
    {
        const int result = mw3_scePthreadSetprio(mw3_scePthreadSelf(), value);
        if (result) std::fprintf(stderr, "ps4: setting priority %d failed (%d)\n", value, result);
    }
    struct Start { void (*body)(void*); void* argument; char name[32]; };
    void* Run(void* raw)
    {
        const Start start = *static_cast<Start*>(raw);
        delete static_cast<Start*>(raw);
        if (start.name[0]) platform::SetThreadName(start.name);
        start.body(start.argument);
        return nullptr;
    }
}

void platform::Initialise() { g_main = ThreadId(); }
uint32_t platform::ThreadId() { return uint32_t(pthread_getthreadid_np()); }
bool platform::IsMainThread() { return g_main && ThreadId() == g_main; }
void platform::SetThreadName(const char* name) { ps4_kit_name_thread(name ? name : PS4_THREAD_PREFIX); }
void platform::LowerThreadPriority() { Priority(700); }
void platform::IdleThreadPriority() { Priority(767); }
// The kit's pthread_create wrapper gives threads access to the app's cores.
// Leave placement to the scheduler until measured game workloads justify pins.
void platform::SetThreadAffinity(ThreadAffinityRole, uint32_t) {}
uint32_t platform::CoreCount(ThreadAffinityRole) { return 0; }
void platform::NoteMainThread() {}
void platform::PlaceMainThread() {}
void platform::PrintBacktrace(const char* why, char)
{
    ps4_trace_callers(why);
}
// Unavailable diagnostics are explicit, not fabricated Linux /proc readings.
uintptr_t platform::ThreadClock() { return 0; }
bool platform::ThreadTime(uintptr_t, uint64_t&) { return false; }
bool platform::ThreadReadyTime(uint32_t, uint64_t&) { return false; }
bool platform::ProcessorLoad(Load&) { return false; }
platform::Memory platform::MemoryState() { return {}; }
// PRX loading requires Orbis module APIs, not POSIX dlopen. Not implemented yet.
void* platform::OpenLibrary(const char*) { return nullptr; }
void* platform::LoadedLibrary(const char*) { return nullptr; }
void* platform::Symbol(void*, const char*) { return nullptr; }

bool platform::StartThread(void (*body)(void*), void* argument, size_t stackBytes, const char* name)
{
    if (!body) return false;
    constexpr size_t page = 16384;
    if (stackBytes > std::numeric_limits<size_t>::max() - (page - 1)) return false;
    if (stackBytes < size_t(PTHREAD_STACK_MIN)) stackBytes = PTHREAD_STACK_MIN;
    stackBytes = (stackBytes + page - 1) & ~(page - 1);
    auto* start = new (std::nothrow) Start{body, argument, {}};
    if (!start) return false;
    std::snprintf(start->name, sizeof start->name, "%s", name ? name : "");
    pthread_attr_t attr;
    int result = pthread_attr_init(&attr);
    if (result) { delete start; return false; }
    result = pthread_attr_setstacksize(&attr, stackBytes);
    if (!result) result = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (!result) result = pthread_create(&thread, &attr, Run, start);
    pthread_attr_destroy(&attr);
    if (result) delete start;
    return result == 0;
}
