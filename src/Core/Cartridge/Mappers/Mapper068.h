#pragma once

#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    // Sunsoft-4. https://www.nesdev.org/wiki/INES_Mapper_068
    class Mapper068 final : public Mapper
    {
    public:
        Mapper068(uint16_t prg, uint16_t chr, MirrorMode mirror, size_t ramSize, bool battery, bool dual);

        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        MirrorMode getMirrorMode() override;
        void reset() override;
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;
        std::vector<uint8_t> getBatteryData() const override;
        bool setBatteryData(const std::vector<uint8_t> &) override;

    private:
        const MirrorMode initialMirror;
        const bool battery, dual;
        std::vector<uint8_t> ram;
        // $8000..$BFFF padrões, $C000/$D000 nametables, $E000 controle, $F000 PRG.
        std::array<uint8_t, 8> regs{};
        bool ramEnabled() const { return (regs[7] & 0x10) && !ram.empty(); }
        uint8_t stateConfig() const;
    };
}