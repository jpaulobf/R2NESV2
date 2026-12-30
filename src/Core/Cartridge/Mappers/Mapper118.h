#pragma once

#include "Core/Cartridge/Mappers/Mapper004.h"
#include "Core/Memory/VRAM/VRAM.h"

namespace R2NES::Core
{
    // TxSROM (TLSROM / TKSROM). A saída CHR A17 do MMC3 dirige CIRAM A10.
    // https://www.nesdev.org/wiki/INES_Mapper_118
    class Mapper118 final : public Mapper004
    {
    public:
        using Mapper004::Mapper004;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        VRAM *getCiram() override { return &ciram; }
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;

    private:
        uint16_t ciramAddress(uint16_t addr) const;
        VRAM ciram;
    };
}