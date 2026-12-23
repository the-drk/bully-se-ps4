// Orbis fault dispatch for the first headless game build. Preserve the kit's
// fatal handler (register dump/crash.log); do not interpret Linux ucontext_t.
#include "crash.h"
#include "log.h"
#include "ps4/title_gate.h"
#include "platform.h"
#include "ps4/signal_context.h"
#include "ps4/write_watch_fault.h"
#include "ps4_kit_diag.h"
#include "ps4/exit_ps4.h"
#include <atomic>
#include <unistd.h>

namespace
{
    ps4signal::Action previous[2]{};
    std::atomic<const char*> step{"none"};
    thread_local const char* threadName = nullptr;
    void Fault(int signal, void* info, void* context)
    {
        if (ps4signal::HandleWriteWatch(signal, info)) return;
        // Restore and retry into the kit's fatal diagnostics. No allocating
        // logger, locks, guest reporting or filesystem code in this handler.
        mw3_ps4_sigaction(signal, &previous[signal == ps4signal::kBus], nullptr);
    }
}
void crash::Install()
{
    static bool installed = false;
    if (installed) return;
    ps4signal::Action action{};
    action.handler = Fault;
    action.flags = ps4signal::kSiginfo | ps4signal::kOnStack;
    if (mw3_ps4_sigaction(ps4signal::kSegv, &action, &previous[0]) != 0)
    { LOGE("PS4: could not install SIGSEGV dispatch"); ps4_kit_exit(1); }
    if (mw3_ps4_sigaction(ps4signal::kBus, &action, &previous[1]) != 0)
    {
        mw3_ps4_sigaction(ps4signal::kSegv, &previous[0], nullptr);
        LOGE("PS4: could not install SIGBUS dispatch"); ps4_kit_exit(1);
    }
    installed = true;
}
void crash::RegisterThread(const char* name) { threadName = name; platform::SetThreadName(name); }
const char* crash::CurrentThreadName() { return threadName; }
void crash::UnregisterThread() { threadName = nullptr; }
void crash::Step(const char* name, const char* what)
{
    step.store(name, std::memory_order_relaxed);
    char trace[256];
    std::snprintf(trace, sizeof trace, PS4_GAME_LABEL " step: %s (%s)", name, what);
    ps4_boot_trace(trace);
    LOGI("step: %s (%s)", name, what);
}
const char* crash::LastStep() { return step.load(std::memory_order_relaxed); }
void crash::DumpAllThreads(const char* why)
{
    LOGW("PS4 thread dump unavailable: %s (step %s)", why ? why : "requested", LastStep());
}
// Bounded by boot_main's independent watchdog. Cross-thread unwinding and the
// desktop hang monitor are deliberately not claimed to work on Orbis yet.
void crash::StartHangMonitor() {}
void crash::StopHangMonitor() {}

extern "C" [[noreturn]] void MW2ReportBadIndirectCall(unsigned int guestAddress)
{
    char trace[128];
    std::snprintf(trace, sizeof trace, PS4_GAME_LABEL " unresolved guest call: %08X (step %s)",
                  guestAddress, crash::LastStep());
    ps4_boot_trace(trace);
    LOGE("indirect call to %08X has no recompiled function (step %s)",
         guestAddress, crash::LastStep());
    // Not a signal handler: normal logging is safe here. Do not continue into
    // a missing target, or report a successful bounded run after this failure.
    std::fflush(nullptr);
    ps4_kit_exit(4);
}
