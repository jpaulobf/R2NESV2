#pragma once

#include "Core/Cartridge/Mappers/Mapper009.h"

namespace R2NES::Core
{
    // MMC4 (FJROM/FKROM). https://www.nesdev.org/wiki/MMC4
    class Mapper010 final : public Mapper009
    {
    public:
        Mapper010(uint16_t prg, uint16_t chr, MirrorMode mirror, Configuration config = {8192, 0})
            : Mapper009(prg, chr, mirror, config, Board::FxROM) {}

        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror, Configuration config = {8192, 0})
        {
            return supportsBoard(prg, chr, mirror, config, Board::FxROM);
        }
    };
}