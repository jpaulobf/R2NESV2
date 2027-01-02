#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"

namespace R2NES::Core
{
    class Mapper132 final : public Mapper
    {
    public:
        Mapper132(uint16_t prg, uint16_t chr, MirrorMode mirror);
        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror);
        bool cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data) override;
        bool cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t) override;
        bool ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override { return false; }
        MirrorMode getMirrorMode() override { return mirrorMode; }
        void reset() override;
        void saveState(std::ostream &os) override;
        void loadState(std::istream &is) override;

    private:
        MirrorMode mirrorMode;
        uint8_t input = 0, accumulator = 0, output = 0, invert = 0, increment = 0;
    };
}