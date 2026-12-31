#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    // Vs. daughterboards only. The cabinet owns RAM, VRAM and controller ports.
    class VsBoard final : public Mapper
    {
    public:
        VsBoard(uint16_t id, uint16_t prg, uint16_t chr) : Mapper(prg, chr), id(id) {}
        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override { return false; }
        MirrorMode getMirrorMode() override { return MirrorMode::FOUR_SCREEN; }
        void reset() override;
        void tick() override;
        bool getIrqFlag() const override { return pending; }
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;

    private:
        const uint16_t id;
        std::array<uint8_t, 8> reg{};
        uint8_t select = 0;
        uint16_t timer = 0;
        bool low = false, enabled = false, pending = false;
    };
}