#pragma once
#include <array>
#include <cstdint>
#include <iosfwd>
#include <string_view>

namespace R2NES::Core
{
    // One cabinet side. PPU and hardware numbers follow NES 2.0 byte 13.
    struct VsSystem
    {
        explicit VsSystem(std::string_view crc, bool nes2, uint8_t model, uint8_t device, bool boardMemory);
        uint8_t ppu = 0, hardware = 0, dip = 0;
        bool swapped = false, service = false, gun = false, mario = false;
        uint8_t portBits(bool second, bool coin1, bool coin2) const;
        const uint32_t *palette(unsigned emphasis = 0) const;
        uint8_t status(uint8_t raw) const;
        bool cpuRead(uint16_t addr, uint8_t &data, bool peek);
        bool cpuWrite(uint16_t addr, uint8_t data);
        bool mapsVram(uint16_t addr) const
        {
            return boardMemory && addr >= 0x2000 && addr < 0x3F00 && (addr & 0x800);
        }
        std::array<uint8_t, 2048> vram{};
        void reset() { index = meter = 0; }
        void save(std::ostream &) const;
        void load(std::istream &);

    private:
        bool boardMemory;
        uint8_t index = 0, meter = 0;
        std::array<uint8_t, 2048> ram{};
    };
}