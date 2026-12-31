#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>

namespace R2NES::Core
{
    // PEC-9588 / CY2000-3. https://www.nesdev.org/wiki/INES_Mapper_164
    class Mapper164 final : public Mapper
    {
    public:
        Mapper164(uint16_t prg, uint16_t chr, uint32_t ramBytes, bool hasEeprom);
        static bool supports(uint16_t prg, uint16_t chr, uint32_t ramBytes);
        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        void onPpuAddress(uint16_t addr, uint32_t) override;
        MirrorMode getMirrorMode() override;
        void reset() override;
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;
        std::vector<uint8_t> getBatteryData() const override;
        bool setBatteryData(const std::vector<uint8_t> &) override;

    private:
        bool mapChr(uint16_t addr, uint32_t &mapped) const;
        void microwire(uint8_t pins);
        std::vector<uint8_t> ram, eeprom;
        uint8_t low = 0, high = 0, mirror = 0;
        uint8_t video = 0; // A13 anterior, A9 e A0 capturados.
        struct Serial
        {
            uint8_t pins = 0, bits = 0, data = 0;
            uint16_t command = 0;
            bool enabled = false, output = true;
        } serial;
    };
}