#pragma once

namespace R2NES::Core
{
    enum class RomRegion
    {
        Unknown,
        Ntsc,
        Pal,
        Multi,
        Dendy
    };

    constexpr bool hasFixedRegion(RomRegion region)
    {
        return region == RomRegion::Ntsc || region == RomRegion::Pal;
    }
}