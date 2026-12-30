#pragma once

#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    // Bandai FCG-1/2 e LZ93D50. https://www.nesdev.org/wiki/INES_Mapper_016
    class Mapper016 final : public Mapper
    {
    public:
        Mapper016(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror, uint8_t submapper, size_t eepromSize);

        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override { return false; }
        const std::array<uint32_t, 4> *directPrgBanks() const { return &prg; }
        MirrorMode getMirrorMode() override;
        void tick() override;
        bool getIrqFlag() const override { return irqActive; }
        void reset() override;
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;
        std::vector<uint8_t> getBatteryData() const override { return eeprom; }
        bool setBatteryData(const std::vector<uint8_t> &) override;

    private:
        void selectPrg(uint8_t bank);
        const MirrorMode initialMirror;
        const uint8_t variant;
        std::array<uint32_t, 4> prg{};
        std::array<uint8_t, 8> chr{};
        uint8_t mirroring = 0;
        uint16_t counter = 0, latch = 0;
        bool irqEnabled = false, irqActive = false;

        // A memória persistente é independente do estado da transferência I²C.
        enum class Phase : uint8_t
        {
            Idle,
            Control,
            Address,
            Write,
            Read,
            MasterAck
        };
        struct Serial
        {
            Phase phase = Phase::Idle;
            uint8_t lines = 0x60, address = 0, shift = 0, bits = 0;
            uint8_t dirty = 0;
            std::array<uint8_t, 4> page{};
        } serial;
        std::vector<uint8_t> eeprom;
        bool dataLine() const;
        void driveSerial(uint8_t lines);
        void receiveByte();
    };
}