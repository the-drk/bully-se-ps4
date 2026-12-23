#pragma once
#include <cstddef>
#include <vector>

namespace ps4memory
{
    // GPU and CPU allocations share physical memory. Do not size each cache
    // independently as if this were a discrete desktop GPU.
    inline constexpr unsigned kTextureBudgetMiB = 384;
    inline constexpr unsigned kArenaMiB = 256;
    inline constexpr std::size_t kScratchBytes = 4u << 20;

    // Call only after upload/staging has consumed the bytes and readers joined.
    // Large textures still decode in full; only their idle storage is released.
    template <class T> void TrimScratch(std::vector<T>& bytes)
    {
        if (bytes.capacity() > kScratchBytes / sizeof(T))
            std::vector<T>().swap(bytes);
    }
}
