#pragma once

// Supplied by the pinned kit: asks the PS4 shell to close the application.
// Raw _exit bypasses that path and can produce an application error without
// invoking our fatal signal handler or writing crash.log.
extern "C" [[noreturn]] void ps4_kit_exit(int status);
