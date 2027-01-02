#include "Core/Cartridge/Mappers/Mapper088.h"
#include <stdexcept>

namespace R2NES::Core
{
    bool Mapper088::supports(uint16_t prg, uint16_t chr, MirrorMode mirror)
    {
        return prg >= 2 && prg <= 8 && !(prg & (prg - 1)) &&
               chr >= 1 && chr <= 16 && !(chr & (chr - 1)) &&
               (mirror == MirrorMode::HORIZONTAL || mirror == MirrorMode::VERTICAL);
    }

    Mapper088::Mapper088(uint16_t prg, uint16_t chr, MirrorMode mirror)
        : Mapper(prg, chr), mirrorMode(mirror)
    {
        if (!supports(prg, chr, mirror))
            throw std::invalid_argument("Unsupported Mapper 88 configuration");
    }

    void Mapper088::reset()
    {
        selected = 0;
        banks.fill(0);
    }

    bool Mapper088::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &)
    {
        if (addr < 0x8000)
            return false;
        const unsigned slot = (addr - 0x8000) >> 13;
        const unsigned count = nPRGBanks * 2;
        const unsigned page = slot < 2 ? banks[6 + slot] & (count - 1) : count - 4 + slot;
        mapped = page * 8192 + (addr & 0x1FFF);
        return true;
    }

    bool Mapper088::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr < 0x8000 || addr >= 0xA000)
            return false;
        if (addr & 1)
            banks[selected] = data & masks[selected];
        else
            selected = data & 7;
        mapped = UINT32_MAX;
        return true;
    }

    bool Mapper088::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        // R0/R1 selecionam pares alinhados. R2-R5 usam a metade superior
        // apenas quando a ROM tem a linha A16 (128 KiB).
        const unsigned slot = addr >> 10;
        const unsigned page = slot < 4 ? banks[slot >> 1] | (slot & 1)
                                       : banks[slot - 2] | 0x40;
        mapped = (page & (nCHRBanks * 8 - 1)) * 1024 + (addr & 0x3FF);
        return true;
    }

    void Mapper088::saveState(std::ostream &os)
    {
        os.put(selected);
        os.write(reinterpret_cast<const char *>(banks.data()), banks.size());
    }

    void Mapper088::loadState(std::istream &is)
    {
        const int next = is.get();
        decltype(banks) values{};
        if (!is.read(reinterpret_cast<char *>(values.data()), values.size()) || next < 0 || next > 7)
        {
            is.setstate(std::ios::failbit);
            return;
        }
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i] & ~masks[i])
            {
                is.setstate(std::ios::failbit);
                return;
            }
        selected = uint8_t(next);
        banks = values;
    }
}