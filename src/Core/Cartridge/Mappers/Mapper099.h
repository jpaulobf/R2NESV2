#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    class Mapper099 final : public Mapper
    {
    public:
        enum class Peer
        {
            None,
            BalloonFight,
            Baseball
        };
        Mapper099(uint16_t prgPages, uint16_t chrBanks, bool hasRam, Peer peer = Peer::None);
        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        MirrorMode getMirrorMode() override { return MirrorMode::FOUR_SCREEN; }
        bool getIrqFlag() const override { return grant; }
        void reset() override
        {
            bank = waitFrames = 0;
            grant = false;
        }
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;

    private:
        const uint16_t prgPages; // 8 KiB por soquete.
        void respondToRelease();
        static constexpr uint8_t DemoDelay = 180;
        const Peer peer;
        bool grant = false;
        uint8_t waitFrames = 0;
        uint8_t bank = 0;
        std::array<uint8_t, 2048> extraVram{};
        std::vector<uint8_t> ram;
    };
}