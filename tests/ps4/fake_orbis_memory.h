#pragma once
// Linux backing for the Orbis memory calls in each standalone test executable.
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>

static int BackingFile()
{
    int fd = int(syscall(SYS_memfd_create, "dmem", 0));
    if (fd >= 0) return fd;
    // WSL1/older kernels do not implement memfd_create. An unlinked temporary
    // file has the same shared-mapping semantics for this fake kernel.
    char path[] = "/tmp/mw3-dmem-XXXXXX";
    fd = mkstemp(path);
    if (fd >= 0) unlink(path);
    return fd;
}
static int g_fd = BackingFile();
static off_t g_next = 0;
static int g_allocations = 0;
static int g_releases = 0;
static bool g_failAllocate = false;
static bool g_failMap = false;
static int g_aliasingCalls = 0;
extern "C" {
size_t sceKernelGetDirectMemorySize(void) { return 0x120000000ull; }
int32_t sceKernelEnableDmemAliasing(void) { ++g_aliasingCalls; return 0; }
int32_t sceKernelReserveVirtualRange(void** a, size_t len, int, size_t)
{ *a = mmap(nullptr, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); return *a == MAP_FAILED; }
int32_t sceKernelAllocateDirectMemory(off_t, off_t, size_t len, size_t, int, off_t* out)
{
    ++g_allocations;
    if (g_failAllocate) return -1;
    *out = g_next; g_next += len; return ftruncate(g_fd, g_next);
}
int32_t sceKernelReleaseDirectMemory(off_t start, size_t len)
{
    ++g_releases;
    if (start + off_t(len) != g_next) return -1;
    g_next = start;
    return ftruncate(g_fd, g_next);
}
int32_t sceKernelMapDirectMemory(void** a, size_t len, int, int, off_t phys, size_t)
{
    if (g_failMap) return -1;
    *a = mmap(*a, len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, g_fd, phys);
    return *a == MAP_FAILED;
}
}
