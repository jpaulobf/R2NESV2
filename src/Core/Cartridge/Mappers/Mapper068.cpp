#include "Core/Cartridge/Mappers/Mapper068.h"
#include <cstring>

namespace R2NES::Core
{
    namespace
    {
        constexpr uint8_t masks[] = {0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x13, 0x1f};
    }

    Mapper068::Mapper068(uint16_t prg, uint16_t chr, MirrorMode mirror, size_t ramSize, bool battery, bool dual)
        : Mapper(prg, chr), initialMirror(mirror), battery(battery), dual(dual), ram(ramSize)
    {
        reset();
    }

    void Mapper068::reset()
    {
        regs.fill(0);
        regs[6] = initialMirror == MirrorMode::HORIZONTAL ? 1 : 0;
        regs[7] = dual ? 8 : 0;
    }

    bool Mapper068::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (addr < 0x8000)
        {
            if (addr < 0x6000 || !ramEnabled())
                return false;
            data = ram[addr & (ram.size() - 1)];
            mapped = 0xffffffff;
            return true;
        }

        // No Dual Cartridge System, D3=0 seleciona o slot externo, aqui vazio.
        // Os vetores em $C000-$FFFF sempre pertencem ao cartucho interno.
        if (dual && addr < 0xc000 && !(regs[7] & 8))
            return false;
        const unsigned last = nPRGBanks - 1;
        const unsigned bank = addr < 0xc000 ? regs[7] & last : last;
        mapped = (bank << 14) | (addr & 0x3fff);
        return true;
    }

    bool Mapper068::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr < 0x8000)
        {
            if (addr < 0x6000 || !ramEnabled())
                return false;
            ram[addr & (ram.size() - 1)] = data;
        }
        else
        {
            const unsigned reg = (addr - 0x8000) >> 12;
            regs[reg] = data & masks[reg];
        }
        mapped = 0xffffffff;
        return true;
    }

    MirrorMode Mapper068::getMirrorMode()
    {
        constexpr MirrorMode modes[] = {MirrorMode::VERTICAL, MirrorMode::HORIZONTAL,
                                        MirrorMode::ONESCREEN_LO, MirrorMode::ONESCREEN_HI};
        return modes[regs[6] & 3];
    }

    bool Mapper068::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr < 0x2000)
        {
            const unsigned bank = regs[addr >> 11] & (nCHRBanks * 4 - 1);
            mapped = (bank << 11) | (addr & 0x7ff);
            return true;
        }
        if (addr >= 0x3f00 || !(regs[6] & 0x10))
            return false;

        // Um bit por nametable, de $2000 a $2C00. A12 não participa do
        // espelhamento. A17 da CHR é forçada a 1 no modo de nametables em ROM.
        constexpr uint8_t highPages[] = {0b1010, 0b1100, 0b0000, 0b1111};
        const unsigned page = (highPages[regs[6] & 3] >> ((addr >> 10) & 3)) & 1;
        const unsigned bank = (0x80 | regs[4 + page]) & (nCHRBanks * 8 - 1);
        mapped = (bank << 10) | (addr & 0x3ff);
        return true;
    }

    bool Mapper068::ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t, uint32_t)
    {
        // Absorve a escrita para que ela não alcance a CIRAM oculta nem a ROM.
        if (addr < 0x2000 || addr >= 0x3f00 || !(regs[6] & 0x10))
            return false;
        mapped = 0xffffffff;
        return true;
    }

    std::vector<uint8_t> Mapper068::getBatteryData() const
    {
        return battery ? ram : std::vector<uint8_t>{};
    }

    bool Mapper068::setBatteryData(const std::vector<uint8_t> &data)
    {
        if (!battery)
            return data.empty();
        if (data.size() != ram.size())
            return false;
        ram = data;
        return true;
    }

    uint8_t Mapper068::stateConfig() const
    {
        return (dual ? 1 : 0) | (battery ? 2 : 0) | (ram.empty() ? 0 : 4);
    }

    void Mapper068::saveState(std::ostream &os)
    {
        os.write("S4V1", 4);
        os.put(stateConfig());
        os.write(reinterpret_cast<const char *>(regs.data()), regs.size());
        if (!ram.empty())
            os.write(reinterpret_cast<const char *>(ram.data()), ram.size());
    }

    void Mapper068::loadState(std::istream &is)
    {
        char tag[4];
        is.read(tag, sizeof(tag));
        if (!is || std::memcmp(tag, "S4V1", 4) || is.get() != stateConfig())
        {
            is.setstate(std::ios::failbit);
            return;
        }
        decltype(regs) next{};
        is.read(reinterpret_cast<char *>(next.data()), next.size());
        for (size_t i = 0; i < next.size(); ++i)
            if (next[i] & ~masks[i])
            {
                is.setstate(std::ios::failbit);
                return;
            }
        std::vector<uint8_t> nextRam(ram.size());
        if (!nextRam.empty())
            is.read(reinterpret_cast<char *>(nextRam.data()), nextRam.size());
        if (is)
        {
            regs = next;
            ram.swap(nextRam);
        }
    }
}