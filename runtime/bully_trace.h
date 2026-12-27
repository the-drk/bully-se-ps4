// Disc-streaming trace for Bully, in a file of its own: the runtime log folds
// lines that differ only in their numbers (log.h), which would eat a code dump.
#pragma once
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace bully
{
    __attribute__((format(printf, 1, 2))) inline void Trace(const char* format, ...)
    {
        static std::mutex lock;
        std::lock_guard guard(lock);
        static std::FILE* file = std::fopen("/data/bully-se-ps4/cdstream-trace.txt", "w");
        if (!file) return;
        va_list args;
        va_start(args, format);
        std::vfprintf(file, format, args);
        va_end(args);
        std::fputc('\n', file);
        std::fflush(file);
    }
}
