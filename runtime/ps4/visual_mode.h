#pragma once

// Clarity defaults; expensive shadow scaling is a separate opt-in experiment.
namespace ps4visual
{
    struct Profile
    {
        bool enabled;
        const char* anisotropy;
        const char* sharpen;
    };

    constexpr Profile Select(bool disabled, bool switchEnabled)
    {
        return (!disabled && switchEnabled) ? Profile{ true, "8", "45" }
                                            : Profile{ false, "1", "0" };
    }
}
