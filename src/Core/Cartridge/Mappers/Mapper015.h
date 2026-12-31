#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"

namespace R2NES::Core
{
    // K-1029 / K-1030P. https://www.nesdev.org/wiki/INES_Mapper_015
    class Mapper015 final : public Mapper
    {
    public:
        enum class Board
        {
            Original,
            Ram,
            Battery,
            PhantasyStar2
        };
        Mapper015(uint16_t prg, uint16_t chr, MirrorMode mirror, Board board = Board::Original);
        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror);
        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        MirrorMode getMirrorMode() override;
        void reset() override;
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;

        std::vector<uint8_t> getBatteryData() const override;
        bool setBatteryData(const std::vector<uint8_t> &data) override;

    private:
        std::vector<uint8_t> ram;
        bool battery;
        Board board;
        uint8_t mode = 0;
        uint8_t latch = 0;
    };
}