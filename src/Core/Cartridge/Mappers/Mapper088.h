#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    // Namcot 108/118 com PPU A12 ligado diretamente a CHR A16.
    class Mapper088 final : public Mapper
    {
    public:
        Mapper088(uint16_t prg, uint16_t chr, MirrorMode mirror);
        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror);
        bool cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &) override;
        bool cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t) override;
        bool ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override { return false; }
        MirrorMode getMirrorMode() override { return mirrorMode; }
        void reset() override;
        void saveState(std::ostream &os) override;
        void loadState(std::istream &is) override;

    private:
        const MirrorMode mirrorMode;
        uint8_t selected = 0;
        std::array<uint8_t, 8> banks{};
        static constexpr std::array<uint8_t, 8> masks{0x3E, 0x3E, 0x3F, 0x3F, 0x3F, 0x3F, 0x0F, 0x0F};
    };
}