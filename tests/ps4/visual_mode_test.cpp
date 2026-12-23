#include "../../runtime/ps4/visual_mode.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

int main()
{
    const auto quality = ps4visual::Select(false, true);
    assert(quality.enabled);
    assert(std::strcmp(quality.anisotropy, "8") == 0);
    assert(std::strcmp(quality.sharpen, "45") == 0);
    for (const auto baseline : { ps4visual::Select(true, true),
                                ps4visual::Select(false, false),
                                ps4visual::Select(true, false) })
    {
        assert(!baseline.enabled);
        assert(std::strcmp(baseline.anisotropy, "1") == 0);
        assert(std::strcmp(baseline.sharpen, "0") == 0);
    }
}
