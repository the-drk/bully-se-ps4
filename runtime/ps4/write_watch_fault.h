#pragma once
#include "signal_context.h"
#include "gpu/memory_watch.h"

namespace ps4signal
{
    // Called before fatal-crash reporting. Other signals and addresses remain
    // the caller's responsibility; no PC adjustment, allocation or logging.
    inline bool HandleWriteWatch(int signal, const void* info)
    {
        return (signal == kSegv || signal == kBus) && info &&
               gpu::watch::HandleFault(reinterpret_cast<const void*>(Address(info)));
    }
}
