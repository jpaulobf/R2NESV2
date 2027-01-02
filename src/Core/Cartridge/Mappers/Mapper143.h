#pragma once
#include "Core/Cartridge/Mappers/Mapper000.h"
#include <stdexcept>

namespace R2NES::Core
{
    class Mapper143 final : public Mapper000
    {
    public:
        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror)
        {
            return (prg == 1 || prg == 2) && chr == 1 &&
                   (mirror == MirrorMode::HORIZONTAL || mirror == MirrorMode::VERTICAL);
        }

        Mapper143(uint16_t prg, uint16_t chr, MirrorMode mirror)
            : Mapper000(prg, chr), mirrorMode(mirror)
        {
            if (!supports(prg, chr, mirror))
                throw std::invalid_argument("Unsupported Mapper 143 configuration");
        }

        bool cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data) override
        {
            if ((addr & 0xE100) != 0x4100)
                return Mapper000::cpuMapRead(addr, mapped, data);

            // SA-NROM: A0-A5 invertidos em D0-D5. D6 e D7 ficam em barramento aberto.
            data = (data & 0xC0) | (~addr & 0x3F);
            mapped = 0xFFFFFFFF;
            return true;
        }

        MirrorMode getMirrorMode() override { return mirrorMode; }

    private:
        MirrorMode mirrorMode;
    };
}