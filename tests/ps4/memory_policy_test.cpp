#include "../../runtime/ps4/memory_policy.h"
#include <cassert>
#include <cstdint>

int main()
{
    static_assert(ps4memory::kTextureBudgetMiB < 1024);
    static_assert(ps4memory::kArenaMiB == 256);
    std::vector<uint8_t> bytes(ps4memory::kScratchBytes, 42);
    const auto* allocation = bytes.data();
    ps4memory::TrimScratch(bytes);
    assert(bytes.data() == allocation && bytes.front() == 42);
    bytes.resize(ps4memory::kScratchBytes + 1);
    ps4memory::TrimScratch(bytes);
    assert(bytes.empty() && bytes.capacity() == 0);
    // Capacity, not current size: a smaller read must not retain a huge buffer.
    bytes.reserve(2 * ps4memory::kScratchBytes);
    bytes.resize(8, 12);
    ps4memory::TrimScratch(bytes);
    assert(bytes.capacity() == 0);
    std::vector<uint32_t> words(ps4memory::kScratchBytes / sizeof(uint32_t) + 1);
    ps4memory::TrimScratch(words);
    assert(words.capacity() == 0);
    ps4memory::TrimScratch(words);
}
