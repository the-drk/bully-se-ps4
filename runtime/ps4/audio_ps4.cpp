#include "audio_ps4.h"
#include "../log.h"
#include "../platform.h"
#include "title_gate.h"
#include <orbis/AudioOut.h>
#include <orbis/UserService.h>
#include <array>
#include <mutex>

namespace ps4speaker { void StartDiagnostic(); }

namespace ps4audio
{
    namespace
    {
        constexpr unsigned kCapacity = 24;
        using Frame = std::array<float, 512>;
        Frame ring[kCapacity];
        std::mutex lock;
        unsigned read = 0, write = 0, held = 0;
        uint64_t dropped = 0;
        int handle = -1;
        bool ready = false;

        void Output(void*)
        {
            uint64_t outputs = 0, silent = 0;
            for (;;)
            {
                alignas(16) Frame frame{};
                {
                    std::lock_guard guard(lock);
                    if (held)
                    {
                        frame = ring[read];
                        read = (read + 1) % kCapacity;
                        --held;
                    }
                    else ++silent;
                }
                // Blocking AudioOut is the consumer clock, never the guest's.
                const int result = sceAudioOutOutput(handle, frame.data());
                if (result < 0)
                {
                    LOGW("ps4 audio: output failed %08X; disabling sink", unsigned(result));
                    { std::lock_guard guard(lock); ready = false; held = 0; }
                    sceAudioOutClose(handle);
                    return;
                }
                if (++outputs % 1875 == 0)
                {
                    unsigned queued;
                    uint64_t drops;
                    { std::lock_guard guard(lock); queued = held; drops = dropped; }
                    LOGI("ps4 audio: %llu output blocks, %llu empty-queue blocks, %llu dropped, %u queued",
                         (unsigned long long)outputs, (unsigned long long)silent, (unsigned long long)drops, queued);
                }
            }
        }
    }

    bool Open()
    {
        const int init = sceAudioOutInit();
        LOGI("ps4 audio: AudioOut init=%08X", unsigned(init));
        // OpenOrbis' audio-wav sample uses the system user for main output.
        // Pad ownership still belongs to the signed-in player; audio need not.
        const auto open = [](int32_t user)
        {
            const int port = sceAudioOutOpen(user, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, 256, 48000,
                                            ORBIS_AUDIO_OUT_PARAM_FORMAT_FLOAT_STEREO);
            LOGI("ps4 audio: open user=%08X main, 256 samples, 48000 Hz stereo float -> %08X",
                 unsigned(user), unsigned(port));
            return port;
        };
        handle = open(ORBIS_USER_SERVICE_USER_ID_SYSTEM);
        if (handle < 0)
        {
            int32_t user = ORBIS_USER_SERVICE_USER_ID_INVALID;
            const int users = sceUserServiceInitialize(nullptr);
            const int result = sceUserServiceGetInitialUser(&user);
            if (result < 0)
            {
                LOGW("ps4 audio: user lookup failed %08X (init %08X)", unsigned(result), unsigned(users));
                return false;
            }
            if (user != ORBIS_USER_SERVICE_USER_ID_SYSTEM) handle = open(user);
            if (handle < 0) { LOGW("ps4 audio: open failed %08X", unsigned(handle)); return false; }
        }
        int volumes[2] = {32768, 32768};
        const int volume = sceAudioOutSetVolume(handle, 3, volumes);
        LOGI("ps4 audio: main output handle=%08X, 48000 Hz stereo float, 256 samples, volume=%08X", unsigned(handle), unsigned(volume));
        { std::lock_guard guard(lock); ready = true; }
        if (!platform::StartThread(Output, nullptr, 2 * 1024 * 1024, PS4_THREAD_PREFIX "-audio-out"))
        {
            { std::lock_guard guard(lock); ready = false; }
            sceAudioOutClose(handle);
            return false;
        }
#ifdef PS4_MW3_CAMPAIGN_HOOKS
        // The controller-speaker reload path is fed by MW3-campaign hooks
        // (runtime/ps4_radio_voices.cpp, apu/xma.cpp); another title has no
        // producer for it, so it must not open a second AudioOut port.
        ps4speaker::StartDiagnostic();
#endif
        return true;
    }

    unsigned QueuedFrames()
    {
        std::lock_guard guard(lock);
        return held;
    }

    void Write(const uint8_t* guestPlanes)
    {
        Frame frame;
        Convert(guestPlanes, frame.data());
        std::lock_guard guard(lock);
        if (!ready) return;
        if (held == kCapacity) { ++dropped; return; }
        ring[write] = frame;
        write = (write + 1) % kCapacity;
        ++held;
    }
}
