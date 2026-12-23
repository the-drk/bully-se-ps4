// The boot logger bypasses FILE/redirection so a missing stderr route cannot
// hide guest errors. Not signal-safe; fatal signals remain the kit's job.
#include "log.h"
#include "title_gate.h"
#include "ps4_kit_diag.h"
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

void mw2log::Write(char level, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    const std::string& line = Line(level, format, args);
    va_end(args);
    const char* suffix = Repeat(line);
    if (!suffix) return;
    static std::mutex lock;
    std::lock_guard guard(lock);
    static const int fd = open(PS4_DATA_ROOT "/" PS4_LOG_NAME, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
    {
        ps4_boot_trace(PS4_GAME_LABEL " runtime log: open failed");
        return;
    }
    const std::string text = line + suffix + "\n";
    size_t at = 0;
    while (at < text.size())
    {
        const ssize_t n = write(fd, text.data() + at, text.size() - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ps4_boot_trace(PS4_GAME_LABEL " runtime log: write failed"); break; }
        at += size_t(n);
    }
}
