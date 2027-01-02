#include "Core/Cartridge/Mappers/Mapper017.h"
#include <algorithm>
#include <stdexcept>

namespace R2NES::Core
{
    bool Mapper017::supports(uint16_t prg, uint16_t chr, MirrorMode mirror, uint8_t submapper)
    {
        return prg >= 2 && prg <= 32 && !(prg & (prg - 1)) &&
               chr <= 32 && !(chr & (chr - 1)) && submapper <= 3 &&
               (mirror == MirrorMode::VERTICAL || mirror == MirrorMode::HORIZONTAL);
    }

    Mapper017::Mapper017(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror,
                         uint8_t submapper, std::vector<uint8_t> payload, const uint8_t *bytes)
        : Mapper(prgBanks, chrBanks), image(std::move(payload)), modified(image.size() / 1024), initialMirror(mirror)
    {
        if (!supports(prgBanks, chrBanks, mirror, submapper) ||
            image.size() != prgBanks * 16384u + (chrBanks ? chrBanks : 1) * 8192u)
            throw std::invalid_argument("Unsupported Mapper 17 configuration");
        if (bytes)
        {
            entry = submapper ? 0x5C00 + submapper * 256 : 0x7000;
            std::copy_n(bytes, trainer.size(), trainer.begin());
        }
        reset();
    }

    void Mapper017::reset()
    {
        mode = 0x47;
        control = initialMirror == MirrorMode::VERTICAL ? 0x23 : 0x33;
        banking = latch = mmc4 = 0;
        counter = 0;
        counting = pending = a12 = false;
        for (unsigned i = 0; i < prg.size(); ++i)
            prg[i] = nPRGBanks * 2 - 4 + i;
        for (unsigned i = 0; i < chr.size(); ++i)
            chr[i] = i;
        for (auto &page : modified)
            page.reset();
        ram.fill(0);
        ram[0x500] = mode;
        std::copy(prg.begin(), prg.end(), ram.begin() + 0x504);
        std::copy(chr.begin(), chr.end(), ram.begin() + 0x510);
        boot = entry != 0;
        if (boot)
            std::copy(trainer.begin(), trainer.end(), ram.begin() + ramOffset(entry));
    }

    uint8_t Mapper017::readMemory(unsigned offset) const
    {
        const auto &page = modified[offset / 1024];
        return page ? (*page)[offset & 1023] : image[offset];
    }

    void Mapper017::writeMemory(unsigned offset, uint8_t data)
    {
        auto &page = modified[offset / 1024];
        if (!page)
        {
            page = std::make_unique<Page>();
            std::copy_n(image.begin() + (offset & ~1023u), page->size(), page->begin());
        }
        (*page)[offset & 1023] = data;
    }

    unsigned Mapper017::prgOffset(uint16_t addr) const
    {
        return (prgPage(addr) % (2 * nPRGBanks)) * 0x2000 + (addr & 0x1FFF);
    }

    unsigned Mapper017::ramOffset(uint16_t addr) const
    {
        return addr - 0x5000 + (addr >= 0x6000 ? ((mode >> 4) & 3) * 0x2000 : 0);
    }

    unsigned Mapper017::prgPage(uint16_t addr) const
    {
        const unsigned slot = (addr >> 13) & 3;
        if (!(banking & 1))
            return prg[slot];
        // Modos legados de 1M com latch em $8000-$FFFF.
        const bool upper = addr >= 0xC000;
        unsigned bank;
        switch (control >> 5)
        {
        case 0:
            bank = upper ? 7 : latch & 7;
            break;
        case 1:
            bank = upper ? 7 : latch >> 2;
            break;
        case 2:
            bank = upper ? 15 : latch & 15;
            break;
        case 3:
            bank = upper ? latch & 15 : 15;
            break;
        case 4:
            return (latch >> 4) * 4 + slot;
        default:
            return 12 + slot;
        }
        return bank * 2 + (slot & 1);
    }

    bool Mapper017::cpuMapPeek(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (addr >= 0x8000)
            data = readMemory(prgOffset(addr));
        else if (addr >= 0x5000)
            data = ram[ramOffset(addr)];
        else if (addr == 0x4500)
            data = 0x40 | (control & 3) | ((control & 0xF0) >> 2);
        else if (addr == 0x4501)
            data = (latch << 2) | banking;
        else
            return false;
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper017::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        // Só o primeiro vetor de reset aponta para o trainer. A ROM fica intacta.
        if (boot && (addr == 0xFFFC || addr == 0xFFFD))
        {
            data = addr == 0xFFFC ? uint8_t(entry) : uint8_t(entry >> 8);
            if (addr == 0xFFFD)
                boot = false;
            mapped = 0xFFFFFFFF;
            return true;
        }
        return cpuMapPeek(addr, mapped, data);
    }

    bool Mapper017::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr >= 0x8000)
        {
            if (!(control & 2))
                writeMemory(prgOffset(addr), data);
            else
            {
                latch = data & 63;
                if (banking)
                    prg[(addr >> 13) & 3] = data >> 2;
            }
        }
        else if (addr >= 0x5000)
            ram[ramOffset(addr)] = data;
        else if ((addr & 0xFFFC) == 0x42FC)
            control = (addr & 3) | (data & 0xF0);
        else if ((addr & 0xFFFC) == 0x43FC)
        {
            banking = addr & 3;
            latch = (latch & 0x3C) | (data & 3);
        }
        else if ((addr >= 0x4500 && addr <= 0x4507) || (addr >= 0x4510 && addr <= 0x451B))
        {
            ram[0x500 + (addr & 31)] = data;
            if (addr >= 0x4510)
                chr[addr - 0x4510] = data;
            else if (addr >= 0x4504)
            {
                prg[addr & 3] = banking ? data >> 2 : data & 63;
                if (banking)
                    latch = data & 63;
            }
            else if (addr == 0x4500)
                mode = data;
            else
            {
                pending = false;
                if (addr == 0x4501)
                    counting = false;
                else if (addr == 0x4502)
                    counter = (counter & 0xFF00) | data;
                else
                {
                    counter = (counter & 0xFF) | (data << 8);
                    counting = true;
                }
            }
        }
        else
            return false;
        mapped = 0xFFFFFFFF;
        return true;
    }

    MirrorMode Mapper017::getMirrorMode()
    {
        if (control & 1)
            return control & 0x10 ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL;
        return control & 0x10 ? MirrorMode::ONESCREEN_HI : MirrorMode::ONESCREEN_LO;
    }

    bool Mapper017::mapChr(uint16_t addr, uint32_t &mapped) const
    {
        unsigned page;
        const unsigned slot = addr >> 10;
        if (addr >= 0x2000)
        {
            if ((mode & 2) || addr >= 0x3F00)
                return false;
            page = chr[8 + (slot & 3)];
        }
        else if (!(mode & 1))
        {
            const unsigned type = control >> 5;
            const unsigned bank = type == 3 ? latch >> 4 : type == 6                           ? latch & 1
                                                       : (type == 0 || type == 2 || type == 7) ? 0
                                                                                               : latch & 3;
            page = bank * 8 + slot;
        }
        else if (!(mode & 4))
        {
            const unsigned pair = (mmc4 >> (slot >> 2)) & 1;
            page = (chr[(slot & 5) | (pair << 1)] & 0xFC) | (slot & 3);
        }
        else
            page = chr[slot];
        mapped = nPRGBanks * 16384u + (page % (nCHRBanks ? nCHRBanks * 8 : 8)) * 1024 + (addr & 1023);
        return true;
    }

    bool Mapper017::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data, uint32_t)
    {
        if (!mapChr(addr, mapped))
            return false;
        data = readMemory(mapped);
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper017::ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if ((control & 0x80) || !mapChr(addr, mapped))
            return false;
        writeMemory(mapped, data);
        mapped = 0xFFFFFFFF;
        return true;
    }

    void Mapper017::onPpuRead(uint16_t addr)
    {
        if ((mode & 5) != 1 || addr >= 0x2000)
            return;
        const uint8_t bit = 1 << (addr >> 12);
        if ((addr & 0xFF8) == 0xFD8)
            mmc4 &= ~bit;
        else if ((addr & 0xFF8) == 0xFE8)
            mmc4 |= bit;
    }

    void Mapper017::clockIrq()
    {
        if (counting && ++counter == 0)
            pending = true;
    }

    void Mapper017::tick()
    {
        if (!(mode & 8))
            clockIrq();
    }

    void Mapper017::onPpuAddress(uint16_t addr, uint32_t)
    {
        const bool high = (addr & 0x1000) != 0;
        if ((mode & 8) && high && !a12)
            clockIrq();
        a12 = high;
    }

    void Mapper017::saveState(std::ostream &os)
    {
        const uint8_t fields[] = {mode, control, banking, latch, mmc4, uint8_t(counter), uint8_t(counter >> 8),
                                  counting, pending, a12, boot};
        os.write(reinterpret_cast<const char *>(fields), sizeof(fields));
        os.write(reinterpret_cast<const char *>(prg.data()), prg.size());
        os.write(reinterpret_cast<const char *>(chr.data()), chr.size());
        os.write(reinterpret_cast<const char *>(ram.data()), ram.size());
        for (const auto &page : modified)
        {
            os.put(page ? 1 : 0);
            if (page)
                os.write(reinterpret_cast<const char *>(page->data()), page->size());
        }
    }

    void Mapper017::loadState(std::istream &is)
    {
        uint8_t f[11];
        decltype(prg) pages;
        decltype(chr) tiles;
        decltype(ram) work;
        if (!is.read(reinterpret_cast<char *>(f), sizeof(f)) || (f[1] & 12) || f[2] > 3 || f[3] > 63 ||
            f[4] > 3 || f[7] > 1 || f[8] > f[7] || f[9] > 1 || f[10] > 1 || (f[10] && !entry) ||
            !is.read(reinterpret_cast<char *>(pages.data()), pages.size()) ||
            *std::max_element(pages.begin(), pages.end()) > 63 ||
            !is.read(reinterpret_cast<char *>(tiles.data()), tiles.size()) ||
            !is.read(reinterpret_cast<char *>(work.data()), work.size()))
        {
            is.setstate(std::ios::failbit);
            return;
        }
        decltype(modified) changes(modified.size());
        for (auto &page : changes)
        {
            const int present = is.get();
            if (present == 0)
                continue;
            if (present != 1)
            {
                is.setstate(std::ios::failbit);
                return;
            }
            page = std::make_unique<Page>();
            if (!is.read(reinterpret_cast<char *>(page->data()), page->size()))
                return;
        }
        modified.swap(changes);
        mode = f[0];
        control = f[1];
        banking = f[2];
        latch = f[3];
        mmc4 = f[4];
        counter = f[5] | (f[6] << 8);
        counting = f[7];
        pending = f[8];
        a12 = f[9];
        boot = f[10];
        prg = pages;
        chr = tiles;
        ram = work;
    }
}