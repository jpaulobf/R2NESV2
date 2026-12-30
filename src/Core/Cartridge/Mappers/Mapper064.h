#pragma once

#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    // Tengen RAMBO-1. https://www.nesdev.org/wiki/RAMBO-1
    class Mapper064 final : public Mapper
    {
    public:
        Mapper064(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror);
        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override { return false; }
        const std::array<uint32_t, 4> *directPrgBanks() const { return &prg; }
        MirrorMode getMirrorMode() override { return horizontal ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL; }
        void onPpuAddress(uint16_t addr, uint32_t) override { a12High = (addr & 0x1000) != 0; }
        void tick() override;
        bool getIrqFlag() const override { return irqActive; }
        void reset() override;
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;

    private:
        void updateBanks();
        void clockCounter();

        const MirrorMode initialMirror;
        std::array<uint32_t, 4> prg{};
        std::array<uint32_t, 8> chr{};
        std::array<uint8_t, 16> regs{};
        uint8_t select = 0;
        bool horizontal = false;

        static constexpr uint8_t qualified = 16, hold = 17;
        uint8_t latch = 0xff, counter = 0, lowM2 = 0;
        bool reloadPending = true;
        uint8_t cpuDivider = 0; // Zero seleciona o modo A12.
        bool a12High = false, irqEnabled = false, irqPending = false, irqActive = false;
    };
}