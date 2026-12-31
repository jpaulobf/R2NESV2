#include "Core/IO/VsSystem.h"
#include <istream>
#include <ostream>

namespace R2NES::Core
{
    // Legacy PRG+CHR CRCs and PPU/controller IDs from MesenNesDB.
    // https://github.com/SourMesen/Mesen2/blob/master/UI/Dependencies/MesenNesDB.txt
    // Header byte 13 takes priority over legacy defaults.
    VsSystem::VsSystem(std::string_view crc, bool nes2, uint8_t model, uint8_t device, bool boardMemory)
        : boardMemory(boardMemory)
    {
        struct Profile
        {
            const char *crc;
            uint8_t model, panel;
        };
        static constexpr Profile profiles[] = {
            {"01357944", 2, 5}, {"07A2F3B2", 10, 7}, {"0FA322C2", 5, 5}, {"12012CD9", 0x32, 4}, {"159EF3C1", 0, 4}, {"16AA4E2D", 2, 7}, {"1CA45A6D", 0x45, 5}, {"2019FE65", 2, 4}, {"21A653C7", 2, 5}, {"2B85420E", 4, 5}, {"40EF00FE", 5, 4}, {"412E5A0D", 10, 7}, {"48361E79", 3, 5}, {"52C501D0", 0x24, 4}, {"535E6152", 9, 4}, {"63ABF889", 3, 5}, {"66471EFE", 0, 6}, {"74F713B4", 4, 4}, {"766C2CAC", 4, 5}, {"7CFF0F84", 5, 4}, {"832CF592", 2, 7}, {"8337E123", 0x12, 5}, {"866F145C", 0x24, 4}, {"889A02A9", 3, 5}, {"89A2FD37", 4, 5}, {"8C0C2DF5", 11, 4}, {"9768E5E0", 0, 5}, {"98E3C75A", 5, 4}, {"9AE2BAA0", 3, 4}, {"ABE1A0C2", 0, 7}, {"ABE8E174", 2, 4}, {"AECA9D42", 2, 5}, {"B1C4C508", 3, 5}, {"C20E9CA7", 8, 5}, {"C31845AB", 2, 7}, {"C95321A8", 4, 4}, {"CA3E9B1A", 2, 4}, {"E26593E1", 3, 5}, {"E45485A5", 0x12, 5}, {"E8B20197", 3, 4}, {"EE8AF512", 2, 5}, {"EF7AF338", 5, 5}, {"F06FC822", 4, 4}, {"F735D926", 2, 5}, {"FB0DDDE7", 5, 4}, {"FFBEF374", 3, 4}, {"D699AE69", 4, 4}, {"F11649E5", 2, 4}, {"01B07343", 3, 4}};
        for (const auto &profile : profiles)
            if (crc == profile.crc)
            {
                if (!nes2)
                    model = profile.model;
                if (!device)
                    device = profile.panel;
                break;
            }
        ppu = model & 15;
        hardware = model >> 4;
        swapped = device == 5;
        gun = device == 7;
        mario = crc == "98E3C75A" || crc == "7CFF0F84";
        if (mario)
            dip = 0x10; // One coin, three lives, bonus at 200 coins.
    }

    uint8_t VsSystem::portBits(bool second, bool coin1, bool coin2) const
    {
        if (second)
            return dip & 0xFC;
        return ((dip & 3) << 3) | (service ? 4 : 0) | (coin1 ? 0x20 : 0) | (coin2 ? 0x40 : 0);
    }

    uint8_t VsSystem::status(uint8_t raw) const
    {
        switch (ppu)
        {
        case 9:
            return (raw & 0xC0) | 0x3D;
        case 10:
            return (raw & 0xE0) | 0x1C;
        case 11:
            return (raw & 0xE0) | 0x1B;
        default:
            return raw;
        }
    }

    // RGB DAC values (octal R,G,B digits), https://www.nesdev.org/wiki/PPU_palettes
    const uint32_t *VsSystem::palette(unsigned emphasis) const
    {
        static constexpr uint16_t dac[5][64] = {
            {0333, 0014, 0006, 0326, 0403, 0503, 0510, 0420, 0320, 0120, 0031, 0040, 0022, 0, 0, 0,
             0555, 0036, 0027, 0407, 0507, 0704, 0700, 0630, 0430, 0140, 0040, 0053, 0044, 0, 0, 0,
             0777, 0357, 0447, 0637, 0707, 0737, 0740, 0750, 0660, 0360, 0070, 0276, 0077, 0, 0, 0,
             0777, 0567, 0657, 0757, 0747, 0755, 0764, 0772, 0773, 0572, 0473, 0276, 0467, 0, 0, 0},
            {0755, 0637, 0700, 0447, 0044, 0120, 0222, 0704, 0777, 0333, 0750, 0503, 0403, 0660, 0320, 0777,
             0357, 0653, 0310, 0360, 0467, 0657, 0764, 0027, 0760, 0276, 0, 0200, 0666, 0444, 0707, 0014,
             0003, 0567, 0757, 0070, 0077, 0022, 0053, 0507, 0, 0420, 0747, 0510, 0407, 0006, 0740, 0,
             0, 0140, 0555, 0031, 0572, 0326, 0770, 0630, 0020, 0036, 0040, 0111, 0773, 0737, 0430, 0473},
            {0, 0750, 0430, 0572, 0473, 0737, 0044, 0567, 0700, 0407, 0773, 0747, 0777, 0637, 0467, 0040,
             0020, 0357, 0510, 0666, 0053, 0360, 0200, 0447, 0222, 0707, 0003, 0276, 0657, 0320, 0, 0326,
             0403, 0764, 0740, 0757, 0036, 0310, 0555, 0006, 0507, 0760, 0333, 0120, 0027, 0, 0660, 0777,
             0653, 0111, 0070, 0630, 0022, 0014, 0704, 0140, 0, 0077, 0420, 0770, 0755, 0503, 0031, 0444},
            {0507, 0737, 0473, 0555, 0040, 0777, 0567, 0120, 0014, 0, 0764, 0320, 0704, 0666, 0653, 0467,
             0447, 0044, 0503, 0027, 0140, 0430, 0630, 0053, 0333, 0326, 0, 0006, 0700, 0510, 0747, 0755,
             0637, 0020, 0003, 0770, 0111, 0750, 0740, 0777, 0360, 0403, 0357, 0707, 0036, 0444, 0, 0310,
             0077, 0200, 0572, 0757, 0420, 0070, 0660, 0222, 0031, 0, 0657, 0773, 0407, 0276, 0760, 0022},
            {0430, 0326, 0044, 0660, 0, 0755, 0014, 0630, 0555, 0310, 0070, 0003, 0764, 0770, 0040, 0572,
             0737, 0200, 0027, 0747, 0, 0222, 0510, 0740, 0653, 0053, 0447, 0140, 0403, 0, 0473, 0357,
             0503, 0031, 0420, 0006, 0407, 0507, 0333, 0704, 0022, 0666, 0036, 0020, 0111, 0773, 0444, 0707,
             0757, 0777, 0320, 0700, 0760, 0276, 0777, 0467, 0, 0750, 0637, 0567, 0360, 0657, 0077, 0120}};
        static const auto colors = []
        {
            std::array<std::array<uint32_t, 64>, 40> table{};
            for (unsigned bank = 0; bank < table.size(); ++bank)
                for (unsigned i = 0; i < 64; ++i)
                {
                    const unsigned rgb = dac[bank / 8][i];
                    auto channel = [&](unsigned bit, unsigned shift)
                    {
                        return (bank & bit) ? 255u : (((rgb >> shift) & 7) * 255 + 3) / 7;
                    };
                    table[bank][i] = 0xFF000000u | channel(1, 6) << 16 | channel(2, 3) << 8 | channel(4, 0);
                }
            return table;
        }();
        const unsigned row = ppu >= 2 && ppu <= 5 ? ppu - 1 : 0;
        return colors[row * 8 + (emphasis & 7)].data();
    }

    bool VsSystem::cpuRead(uint16_t addr, uint8_t &data, bool peek)
    {
        if (boardMemory && addr >= 0x6000 && addr < 0x8000)
        {
            data = ram[addr & 0x7FF];
            return true;
        }
        // Namco serial response tables and Xevious latch:
        // https://github.com/mamedev/mame/blob/master/src/mame/nintendo/vsnes.cpp
        if ((hardware == 1 || hardware == 2) && (addr == 0x5E00 || addr == 0x5E01))
        {
            static constexpr uint8_t responses[2][32] = {
                {0xff, 0xfd, 0xf5, 0xf4, 0xb4, 0xb4, 0xa6, 0x2e, 0x2f, 0x6f, 0x6f, 0x7d, 0xd5, 0xd4, 0x94, 0x94,
                 0x86, 0x2e, 0x2f, 0x6f, 0x6b, 0x79, 0xd1, 0xd0, 0x92, 0x92, 0x8d, 0x65, 0x64, 0x34, 0xb0, 0xa2},
                {0xff, 0xbf, 0xb7, 0x97, 0x97, 0x17, 0x57, 0x4f, 0x6f, 0x6b, 0xeb, 0xa9, 0xb1, 0x90, 0x94, 0x14,
                 0x56, 0x4e, 0x6f, 0x6b, 0xeb, 0xa9, 0xb1, 0x90, 0xd4, 0x5c, 0x3e, 0x26, 0x87, 0x83, 0x13, 0x00}};
            data = (addr & 1) ? responses[hardware - 1][index] : 0;
            if (!peek)
                index = (addr & 1) ? (index + 1) & 31 : 0;
            return true;
        }
        if (hardware == 3)
        {
            switch (addr)
            {
            case 0x54FF:
                if (!peek)
                    index ^= 1;
                data = 5;
                return true;
            case 0x5678:
                data = index ? 1 : 0;
                return true;
            case 0x578F:
                data = index ? 0x89 : 0xD1;
                return true;
            case 0x5567:
                data = index ? 0x37 : 0x3E;
                return true;
            }
        }
        if ((addr & 0xE020) != 0x4020)
            return false;
        data = (data & 0xFE) | meter;
        return true;
    }

    bool VsSystem::cpuWrite(uint16_t addr, uint8_t data)
    {
        if (boardMemory && addr >= 0x6000 && addr < 0x8000)
            ram[addr & 0x7FF] = data;
        else if ((addr & 0xE020) == 0x4020)
            meter = data & 1;
        else
            return false;
        return true;
    }

    void VsSystem::save(std::ostream &os) const
    {
        os.put(index);
        os.put(meter);
        if (boardMemory)
        {
            os.write(reinterpret_cast<const char *>(ram.data()), ram.size());
            os.write(reinterpret_cast<const char *>(vram.data()), vram.size());
        }
    }

    void VsSystem::load(std::istream &is)
    {
        const int nextIndex = is.get(), nextMeter = is.get();
        if (!is || nextIndex > 31 || nextMeter > 1)
        {
            is.setstate(std::ios::failbit);
            return;
        }
        if (boardMemory)
        {
            is.read(reinterpret_cast<char *>(ram.data()), ram.size());
            is.read(reinterpret_cast<char *>(vram.data()), vram.size());
        }
        index = static_cast<uint8_t>(nextIndex);
        meter = static_cast<uint8_t>(nextMeter);
    }
}