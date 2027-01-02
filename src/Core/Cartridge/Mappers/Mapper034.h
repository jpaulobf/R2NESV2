#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    class Mapper034 final : public Mapper
    {
    public:
        enum class Board : uint8_t
        {
            BNROM,
            NINA,
            DragonBall,
            Titanic
        };
        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror, Board board);
        Mapper034(uint16_t prg, uint16_t chr, MirrorMode mirror, Board board);
        bool cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data) override;
        bool cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t) override;
        bool ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t, uint32_t) override;
        MirrorMode getMirrorMode() override { return mirrorMode; }
        void reset() override;
        void saveState(std::ostream &os) override;
        void loadState(std::istream &is) override;
        std::vector<uint8_t> getBatteryData() const override;
        bool setBatteryData(const std::vector<uint8_t> &data) override;

    private:
        const MirrorMode mirrorMode;
        const Board board;
        std::vector<uint8_t> ram;
        uint8_t prgBank = 0;
        std::array<uint8_t, 2> chrBank{};
        bool splitChr() const { return board == Board::NINA || board == Board::DragonBall; }
    };
}