// Bully SE PS4 entry point: untimed rendering alpha, bounded headless probe.
#include "run.h"
#include "platform.h"
#include "ps4_kit_diag.h"
#include "ps4/exit_ps4.h"
#include "ps4/boot_progress.h"
#include "ps4/title_gate.h"
#include "ps4/memory_policy.h"
#include "ps4/iso_extract_ps4.h"
#include "install/install.h"
#include "ps4_kit.h"
#include "stutters.h"
#ifdef MW2_WAIT_REPORT
#include "kernel/kernel.h"
#endif
#ifdef BULLY_PS4_RENDER
#include "gpu/vulkan/renderer.h"
#include "gpu/internal.h"
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>
#include <cstdint>
#include <fcntl.h>

extern "C" uint64_t sceKernelGetProcessTime(void);
extern "C" int sceKernelUsleep(unsigned int);

PS4_DIAG_DATA_DIR(PS4_DATA_ROOT);
namespace
{
#ifdef BULLY_PS4_RENDER
    constexpr unsigned kGuestSeconds = 0;
    constexpr unsigned kWatchdogSeconds = 0;
#else
    constexpr unsigned kGuestSeconds = 20;
    constexpr unsigned kWatchdogSeconds = 60;
#endif

    struct DescriptorSnapshot
    {
        unsigned open = 0;
        uint64_t limit = 0;
        uint64_t scanned = 0;
        bool valid = false;
    };

    DescriptorSnapshot CountOpenDescriptors()
    {
        DescriptorSnapshot result{};
        struct rlimit limits{};
        if (getrlimit(RLIMIT_NOFILE, &limits) != 0) return result;
        result.valid = true;
        result.limit = static_cast<uint64_t>(limits.rlim_cur);
        // The PS4 process limit is normally small. Cap defensive scanning if
        // an SDK/runtime reports an unexpectedly large descriptor ceiling.
        result.scanned = result.limit > 4096 ? 4096 : result.limit;
        for (uint64_t fd = 0; fd < result.scanned; ++fd)
            if (fcntl(static_cast<int>(fd), F_GETFD) != -1) ++result.open;
        return result;
    }

    void Deadline(void*)
    {
        const uint64_t start = sceKernelGetProcessTime();
        uint64_t nextTrace = 5000000;
#ifdef MW2_WAIT_REPORT
        // A stall is no file opened for ten seconds: then the blocked waits are logged.
        uint64_t lastOpens = 0, openSeenAt = 0, nextWaitReport = 0;
#endif
#ifdef BULLY_PS4_RENDER
        // Statistical occupancy, not exact durations: no per-draw clocks or
        // logging on the renderer hot path. Each window has about 50 samples.
        const char* stages[64]{};
        unsigned samples[64]{}, stageCount = 0;
#endif
        // POSIX sleep may return early (including during crash handling).
        // Check elapsed time rather than claiming any wakeup is the deadline.
        while (!kWatchdogSeconds || sceKernelGetProcessTime() - start < uint64_t(kWatchdogSeconds) * 1000000)
        {
            sceKernelUsleep(100000);
#ifdef BULLY_PS4_RENDER
            const char* stage = gpu::detail::CurrentDrawStage();
            if (stage)
            {
                unsigned i = 0;
                while (i < stageCount && std::strcmp(stages[i], stage) != 0) ++i;
                if (i == stageCount && stageCount < 64) stages[stageCount++] = stage;
                if (i < stageCount) ++samples[i];
            }
#endif
            const uint64_t elapsed = sceKernelGetProcessTime() - start;
#ifdef MW2_WAIT_REPORT
            const uint64_t opens = bootprogress::opens.load(std::memory_order_relaxed);
            if (opens != lastOpens)
            {
                lastOpens = opens;
                openSeenAt = elapsed;
            }
            else if (elapsed - openSeenAt >= 10000000 && elapsed >= nextWaitReport)
            {
                nextWaitReport = elapsed + 10000000;
                ps4_boot_trace(PS4_GAME_LABEL " stall: no file opened for 10 seconds; blocked waits follow");
                kernel::ReportWaits();
            }
#endif
            if (elapsed >= nextTrace)
            {
                char trace[96];
                std::snprintf(trace, sizeof trace, PS4_GAME_LABEL " progress monitor alive: %llu seconds",
                              (unsigned long long)(elapsed / 1000000));
                ps4_boot_trace(trace);
                char progress[512];
                std::snprintf(progress, sizeof progress,
                    PS4_GAME_LABEL " progress: opens=%llu ok=%llu reads_requested=%llu reads_completed=%llu bytes=%llu ring_started=%llu ring_completed=%llu dwords=%llu swaps=%llu vblanks=%llu",
                    (unsigned long long)bootprogress::opens.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::openOk.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::readRequests.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::readsDone.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::bytesRead.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::ringStarted.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::ringDone.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::dwordsDone.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::swaps.load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::vblanks.load(std::memory_order_relaxed));
                ps4_boot_trace(progress);
                // Reclaim empty overflow heaps and record live ownership. A
                // texture budget alone cannot describe CPU/driver heap growth.
                ps4_heap_trim();
                char heap[256];
                ps4rt_heap_report(heap, sizeof heap);
                int overflow = 0;
                const size_t used = ps4_heap_in_use_mib(&overflow);
                std::snprintf(progress, sizeof progress,
                    PS4_GAME_LABEL " memory: heap_live=%zu MiB overflow_heaps=%d; %s", used, overflow, heap);
                ps4_boot_trace(progress);
                const DescriptorSnapshot descriptors = CountOpenDescriptors();
                std::snprintf(progress, sizeof progress,
                    PS4_GAME_LABEL " descriptors: valid=%u open=%u limit=%llu scanned=%llu",
                    descriptors.valid ? 1u : 0u, descriptors.open,
                    (unsigned long long)descriptors.limit,
                    (unsigned long long)descriptors.scanned);
                ps4_boot_trace(progress);
#ifdef BULLY_PS4_RENDER
                uint64_t pipelineUs = 0, pipelineWaits = 0;
                vk::renderer::StoodForPipelines(pipelineUs, pipelineWaits);
                std::snprintf(progress, sizeof progress,
                    PS4_GAME_LABEL " perf cumulative us: shaders=%llu pipelines=%llu new_textures=%llu refreshed_textures=%llu gpu_waits=%llu queries=%llu ring=%llu pipeline_standing=%llu waits=%llu",
                    (unsigned long long)bootprogress::costUs[stutters::kShaders].load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::costUs[stutters::kPipelines].load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::costUs[stutters::kNewTextures].load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::costUs[stutters::kRefreshedTextures].load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::costUs[stutters::kGpuWaits].load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::costUs[stutters::kQueryReads].load(std::memory_order_relaxed),
                    (unsigned long long)bootprogress::costUs[stutters::kRingBatches].load(std::memory_order_relaxed),
                    (unsigned long long)pipelineUs, (unsigned long long)pipelineWaits);
                ps4_boot_trace(progress);
                unsigned top = 0, total = 0;
                for (unsigned i = 0; i < stageCount; ++i)
                {
                    total += samples[i];
                    if (samples[i] > samples[top]) top = i;
                }
                if (total)
                {
                    std::snprintf(progress, sizeof progress,
                        PS4_GAME_LABEL " stage samples: dominant=%s count=%u/%u (100ms sampling, not CPU/GPU time)",
                        stages[top], samples[top], total);
                    ps4_boot_trace(progress);
                    for (unsigned i = 0; i < stageCount; ++i) samples[i] = 0;
                }
#endif
                nextTrace = elapsed + 5000000;
            }
        }
        // Avoid waiting on guest/runtime logging locks when it is hung.
        char trace[96];
        std::snprintf(trace, sizeof trace, PS4_GAME_LABEL " boot: %u-second hard deadline reached", kWatchdogSeconds);
        ps4_boot_trace(trace);
        ps4_kit_exit(2);
    }

    bool ExtractIso(const std::filesystem::path& isoPath,
                    const std::filesystem::path& gameDir,
                    std::string& error,
                    ps4iso::ProgressReport report,
                    void* user)
    {
        install::SetGameFolder(gameDir);
        return install::InstallFrom(isoPath, error, report, user, false);
    }
}
int main()
{
    mkdir(PS4_DATA_ROOT, 0777);
    if (chdir(PS4_DATA_ROOT) != 0) return 1;
    const int log = open(PS4_DATA_ROOT "/" PS4_LOG_NAME, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (log >= 0) close(log);
    setenv("MW2_LOG_FILE", PS4_DATA_ROOT "/" PS4_LOG_NAME, 1);
    setenv("MW2_NETWORK", "none", 1);
    char seconds[16];
    std::snprintf(seconds, sizeof seconds, "%u", kGuestSeconds);
    setenv("MW2_RUN_SECONDS", seconds, 1);
    char deadlines[128];
    std::snprintf(deadlines, sizeof deadlines, PS4_GAME_LABEL " boot limits: guest %u seconds, watchdog %u seconds",
                  kGuestSeconds, kWatchdogSeconds);
    ps4_boot_trace(deadlines);
    // Extract an Xbox 360 .iso dropped in PS4_DATA_ROOT into PS4_DATA_ROOT/game
    // before starting the boot watchdog or guest runtime.
    std::string isoError;
    const ps4iso::Status isoStatus = ps4iso::EnsureGameExtracted(
        PS4_DATA_ROOT, PS4_DATA_ROOT "/game", ExtractIso, ps4_boot_trace, &isoError);
    if (isoStatus == ps4iso::Status::NoSource || isoStatus == ps4iso::Status::Failed)
    {
        ps4_boot_trace(PS4_GAME_LABEL " boot aborted: game files unavailable");
        return 1;
    }
#ifdef BULLY_PS4_RENDER
    mkdir(PS4_DATA_ROOT "/cache", 0777);
    mkdir(PS4_DATA_ROOT "/cache/mesa", 0777);
    setenv("MESA_SHADER_CACHE_DIR", PS4_DATA_ROOT "/cache/mesa", 0);
    char memoryOption[16];
    std::snprintf(memoryOption, sizeof memoryOption, "%u", ps4memory::kTextureBudgetMiB);
    setenv("MW2_TEXTURE_BUDGET_MB", memoryOption, 1);
    std::snprintf(memoryOption, sizeof memoryOption, "%u", ps4memory::kArenaMiB);
    setenv("MW2_ARENA_MB", memoryOption, 1);
    // Sample live allocation sites for long-session OOM diagnosis (~3.5 MiB
    // profiler tables). The monitor emits a profile approximately every minute.
    ps4_kit_set_heap_profiler(1);
    setenv("MW2_PIPELINE_CACHE", PS4_DATA_ROOT "/cache/pipeline.vkcache", 1);
    setenv("MW2_SHADER_CACHE", PS4_DATA_ROOT "/cache/shaders.bin", 1);
    // Finish the known pipeline set before guest play, rather than contend
    // with the guest for compilation or meet unfinished warmup work at a draw.
    setenv("MW2_SHADER_PREWARM_ALL", "1", 1);
    ps4_boot_trace(PS4_GAME_LABEL " performance test: untimed; recorded pipelines prewarmed before play; render FPS overlay");
#else
    ps4_boot_trace(PS4_GAME_LABEL " headless boot: experimental, no graphics/audio/controller output");
#endif
#if defined(BULLY_TITLE)
    if (access(PS4_DATA_ROOT "/disable-motion-blur", F_OK) == 0)
    {
        setenv("BULLY_MOTION_BLUR", "0", 1);
        ps4_boot_trace(PS4_GAME_LABEL " option: disable-motion-blur marker present");
    }
    if (access(PS4_DATA_ROOT "/xaudio-core0", F_OK) == 0)
    {
        setenv("BULLY_AUDIO_CORE", "0", 1);
        ps4_boot_trace(PS4_GAME_LABEL " option: xaudio-core0 marker present (KPCR+268 = 0)");
    }
#elif defined(WAW_TITLE) && !defined(WAW_TITLE_MP)
    // World at War: one executable carries the campaign and Nazi Zombies. By
    // default the game starts at its menus; with this marker file present it
    // starts Nacht der Untoten straight away (runtime/waw_zombies.cpp), which
    // is what the Android and Windows launchers do. The campaign's progress is
    // not touched. Remove the file and restart for the menus.
    if (access(PS4_DATA_ROOT "/zombies", F_OK) == 0)
    {
        setenv("MW2_CONTENT_LEVEL", "nazi_zombie_prototype", 0);
        ps4_boot_trace(PS4_GAME_LABEL " start: zombies marker present, Nacht der Untoten after start-up");
    }
#endif
    if (!platform::StartThread(Deadline, nullptr, 2 * 1024 * 1024, PS4_THREAD_PREFIX "-progress")) return 1;
    char app[] = PS4_APP_NAME;
    std::string xexPath = ps4iso::FindDefaultXex(PS4_DATA_ROOT "/game").string();
    if (xexPath.empty()) xexPath = PS4_DATA_ROOT "/game/default.xex";
    char game[] = PS4_DATA_ROOT "/game";
    char* argv[] = {app, xexPath.data(), game, nullptr};
    const int result = mw2::Run(3, argv);
    char trace[96];
    std::snprintf(trace, sizeof trace, PS4_GAME_LABEL " runtime returned: code %d", result);
    ps4_boot_trace(trace);
    return result;
}
