#include "Core/Cartridge/Mappers/VsBoard.h"

namespace R2NES::Core
{
    void VsBoard::reset()
    {
        reg.fill(0);
        select = timer = 0;
        low = enabled = pending = false;
    }

    bool VsBoard::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &)
    {
        if (addr < 0x8000)
            return false;
        const unsigned slot = (addr - 0x8000) >> 13;
        const unsigned pages = nPRGBanks * 2;
        unsigned page = pages - 4 + slot;
        if (id == 67 && slot < 2)
            page = reg[4] * 2 + slot;
        else if (id == 75 && slot < 3)
            page = reg[slot];
        else if (id == 206 && slot < 2)
            page = reg[6 + slot];
        mapped = (page % pages) * 8192 + (addr & 8191);
        return true;
    }

    bool VsBoard::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr < 0x8000)
            return false;
        mapped = UINT32_MAX;
        if (id == 206) // Namco 108
        {
            if (addr < 0xA000)
            {
                if (addr & 1)
                    reg[select] = data;
                else
                    select = data & 7;
            }
        }
        else if (id == 75) // Konami VRC1
        {
            switch (addr >> 12)
            {
            case 8:
            case 10:
            case 12:
                reg[(addr - 0x8000) >> 13] = data & 15;
                break;
            case 9:
                reg[3] = data;
                break;
            case 14:
            case 15:
                reg[4 + ((addr >> 12) & 1)] = data & 15;
                break;
            }
        }
        else // Sunsoft-3
        {
            if (!(addr & 0x800))
                pending = false;
            else if (addr < 0xC000)
                reg[(addr >> 12) & 3] = data & 63;
            else if (addr < 0xD000)
            {
                timer = low ? (timer & 0xFF00) | data : (timer & 255) | (data << 8);
                low = !low;
            }
            else if (addr < 0xE000)
            {
                enabled = data & 16;
                low = false;
            }
            else if (addr >= 0xF000)
                reg[4] = data & 15;
        }
        return true;
    }

    bool VsBoard::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        const unsigned slot = addr >> 10;
        unsigned page;
        if (id == 206)
            page = slot < 4 ? (reg[slot >> 1] & 62) | (slot & 1) : reg[slot - 2] & 63;
        else if (id == 75)
        {
            const unsigned half = addr >> 12;
            const unsigned bank = reg[4 + half] | ((reg[3] << (3 - half)) & 16);
            page = bank * 4 + (slot & 3);
        }
        else
            page = reg[slot >> 1] * 2 + (slot & 1);
        mapped = (page % (nCHRBanks * 8)) * 1024 + (addr & 1023);
        return true;
    }

    void VsBoard::tick()
    {
        if (enabled && timer-- == 0)
        {
            pending = true;
            enabled = false;
        }
    }

    void VsBoard::saveState(std::ostream &os)
    {
        os.write(reinterpret_cast<const char *>(reg.data()), reg.size());
        os.put(select);
        os.put(timer & 255);
        os.put(timer >> 8);
        os.put(low | (enabled << 1) | (pending << 2));
    }

    void VsBoard::loadState(std::istream &is)
    {
        auto registers = reg;
        is.read(reinterpret_cast<char *>(registers.data()), registers.size());
        const int next = is.get(), lo = is.get(), hi = is.get(), flags = is.get();
        if (!is || next > 7 || flags > (id == 67 ? 7 : 0))
        {
            is.setstate(std::ios::failbit);
            return;
        }
        reg = registers;
        select = next;
        timer = lo | (hi << 8);
        low = flags & 1;
        enabled = flags & 2;
        pending = flags & 4;
    }
}