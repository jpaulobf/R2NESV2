#include "Core/Cartridge/Mappers/Mapper228.h"
#include <stdexcept>

namespace R2NES::Core
{
    // Active Enterprises: https://www.nesdev.org/wiki/INES_Mapper_228
    bool Mapper228::supports(uint16_t prg, uint16_t chr, MirrorMode mirror)
    {
        return ((prg == 16 && chr == 16) || (prg == 96 && chr == 64)) &&
               (mirror == MirrorMode::HORIZONTAL || mirror == MirrorMode::VERTICAL);
    }

    Mapper228::Mapper228(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror)
        : Mapper(prgBanks, chrBanks)
    {
        if (!supports(prgBanks, chrBanks, mirror))
            throw std::invalid_argument("Unsupported Mapper 228 configuration");
    }

    bool Mapper228::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &)
    {
        if (addr < 0x8000)
            return false;
        unsigned bank = prg;
        if (nPRGBanks == 96)
        {
            // Action 52: os chips 0, 1 e 3 estão contíguos no arquivo.
            if (bank >= 96)
                bank -= 32;
            else if (bank >= 64)
                return false; // Chip 2 ausente: barramento aberto.
        }
        else
            bank &= 15; // Cheetah Men II tem um único chip de 256 KiB.

        if (!mirror16K)
            bank = (bank & ~1u) | ((addr >> 14) & 1);
        mapped = bank * 0x4000 + (addr & 0x3FFF);
        return true;
    }

    bool Mapper228::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr < 0x8000)
            return false;
        prg = (addr >> 6) & 0x7F;
        chr = ((addr & 15) << 2) | (data & 3);
        mirror16K = (addr & 0x20) != 0;
        horizontal = (addr & 0x2000) != 0;
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper228::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        mapped = (chr & (nCHRBanks - 1)) * 0x2000 + addr;
        return true;
    }

    bool Mapper228::ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t)
    {
        return false;
    }

    MirrorMode Mapper228::getMirrorMode()
    {
        return horizontal ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL;
    }

    void Mapper228::reset()
    {
        prg = chr = 0;
        mirror16K = horizontal = false;
    }

    void Mapper228::saveState(std::ostream &os)
    {
        os.put(char(prg));
        os.put(char(chr));
        os.put(char(mirror16K | (horizontal << 1)));
    }

    void Mapper228::loadState(std::istream &is)
    {
        const int bank = is.get();
        const int tiles = is.get();
        const int flags = is.get();
        if (!is || bank > 127 || tiles > 63 || flags > 3)
        {
            is.setstate(std::ios::failbit);
            return;
        }
        prg = uint8_t(bank);
        chr = uint8_t(tiles);
        mirror16K = flags & 1;
        horizontal = flags & 2;
    }
}