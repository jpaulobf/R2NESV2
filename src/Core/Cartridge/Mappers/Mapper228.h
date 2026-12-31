#pragma once

#include "Core/Cartridge/Mappers/Mapper.h"

namespace R2NES::Core
{
    class Mapper228 final : public Mapper
    {
    public:
        Mapper228(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror);
        static bool supports(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror);

        bool cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data) override;
        bool cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t clock) override;
        bool ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data, uint32_t clock) override;
        bool ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t clock) override;
        MirrorMode getMirrorMode() override;
        void reset() override;
        void saveState(std::ostream &os) override;
        void loadState(std::istream &is) override;

    private:
        // A6-A12 selecionam o banco e o chip. A5 e A13 controlam o modo e o espelhamento.
        uint8_t prg = 0;
        uint8_t chr = 0;
        bool mirror16K = false;
        bool horizontal = false;
    };
}