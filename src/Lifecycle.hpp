// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Boot-aware overlay lifecycle helpers.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once
#include <cstdint>

namespace NF::Overlay::Lifecycle
{
    // Private on-disk attempt record; independent of the resident wire protocol.
    struct Stamp
    {
        std::uint32_t magic = 0x4e464c31u, version = 1;
        std::uint64_t bootTag = 0, uptimeMs = 0, check = 0;
    };

    static_assert(sizeof(Stamp) == 32);

    // The loader supplies this invariant kernel-session address. Never store
    // or log the actual address. An unavailable value is not evidence of reboot.
    constexpr std::uint64_t BootTag(std::uint64_t dataBase)
    {
        if ((dataBase & 0xffff800000000000ULL) != 0xffff800000000000ULL || (dataBase & 0xfff))
            return 0;
        return (dataBase ^ 0x4e69676874467972ULL) * 0x9e3779b97f4a7c15ULL;
    }

    constexpr std::uint64_t Check(const Stamp& stamp)
    {
        const auto mixed = (stamp.bootTag ^ 0xaebac395ab1f08baULL) * 0x100000001b3ULL;
        return (mixed ^ stamp.uptimeMs) * 0x100000001b3ULL;
    }

    constexpr Stamp Seal(Stamp stamp)
    {
        stamp.check = Check(stamp);
        return stamp;
    }

    constexpr bool Valid(const Stamp& stamp)
    {
        return stamp.magic == 0x4e464c31u && stamp.version == 1 && stamp.uptimeMs != 0 && stamp.check == Check(stamp);
    }

    // Only call after a fresh Hello failed to answer. A wall-clock change,
    // missing/corrupt marker, or mere timeout is not evidence of a new boot.
    constexpr bool NewBoot(const Stamp& saved, const Stamp& current)
    {
        if (!Valid(saved) || !Valid(current))
            return false;
        if (saved.bootTag && current.bootTag && saved.bootTag != current.bootTag)
            return true;
        // The shared monotonic clock cannot run backwards within one boot.
        return saved.uptimeMs > current.uptimeMs && saved.uptimeMs - current.uptimeMs >= 1000;
    }
}
