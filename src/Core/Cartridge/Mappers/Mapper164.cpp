#include "Core/Cartridge/Mappers/Mapper164.h"
#include <algorithm>
#include <stdexcept>

namespace R2NES::Core
{
    bool Mapper164::supports(uint16_t prg, uint16_t chr, uint32_t ramBytes)
    {
        return prg && prg <= 128 && !(prg & (prg - 1)) && !chr &&
               (ramBytes == 0 || ramBytes == 2048 || ramBytes == 8192);
    }

    Mapper164::Mapper164(uint16_t prg, uint16_t chr, uint32_t ramBytes, bool hasEeprom)
        : Mapper(prg, chr), eeprom(hasEeprom ? 512 : 0, 0xFF)
    {
        if (!supports(prg, chr, ramBytes))
            throw std::invalid_argument("Unsupported Mapper 164 configuration");
        ram.resize(ramBytes);
    }

    bool Mapper164::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (addr >= 0x8000)
        {
            unsigned bank;
            if (low & 0x10)
                bank = ((low & 15) << 1) | ((addr >> 14) & 1);
            else if (addr < 0xC000)
                bank = (low & 15) | ((low & 0x20) >> 1);
            else
                bank = (low & 0x40) ? 28 + ((low & 1) << 1) : 31;
            bank = ((high << 5) | bank) & (nPRGBanks - 1);
            mapped = bank * 0x4000 + (addr & 0x3FFF);
            return true;
        }
        if (addr >= 0x6000 && !ram.empty())
            data = ram[addr & (ram.size() - 1)];
        else if ((addr & 0xFF00) == 0x5500 && !eeprom.empty())
            data = serial.output ? 0 : 4;
        else
            return false;
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper164::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr >= 0x6000 && addr < 0x8000 && !ram.empty())
            ram[addr & (ram.size() - 1)] = data;
        else
        {
            switch (addr >> 8)
            {
            case 0x50:
                low = data;
                break;
            case 0x51:
                high = data & 3;
                break;
            case 0x52:
                if (!eeprom.empty())
                    microwire(data & 0x15);
                break;
            case 0x53:
                mirror = data & 0x80;
                break;
            default:
                return false;
            }
        }
        mapped = 0xFFFFFFFF;
        return true;
    }

    MirrorMode Mapper164::getMirrorMode()
    {
        return (low & 0x10) && !mirror ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL;
    }

    void Mapper164::onPpuAddress(uint16_t addr, uint32_t)
    {
        if (!(addr & 0x2000))
            video &= 3;
        else if (!(video & 4))
            video = 4 | ((addr >> 8) & 2) | (addr & 1);
    }

    bool Mapper164::mapChr(uint16_t addr, uint32_t &mapped) const
    {
        if (addr >= 0x2000)
            return false;
        mapped = addr;
        if (low & 0x80)
            mapped = (addr & 0x0FF7) | ((video & 1) << 3) | ((video & 2) << 11);
        return true;
    }

    bool Mapper164::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        return mapChr(addr, mapped);
    }

    bool Mapper164::ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t, uint32_t)
    {
        return mapChr(addr, mapped);
    }

    void Mapper164::reset()
    {
        low = high = mirror = video = 0;
        serial = {};
    }

    // 93C66 em modo x8. O bit de início precede 2 bits de operação e 9 de endereço.
    void Mapper164::microwire(uint8_t pins)
    {
        auto &s = serial;
        const bool rising = !(s.pins & 4) && (pins & 4);
        s.pins = pins;
        if (!(pins & 0x10))
        {
            s.command = s.bits = s.data = 0;
            s.output = true;
            return;
        }
        if (!rising)
            return;
        const unsigned bit = pins & 1;
        if (s.bits < 12)
        {
            if (!s.bits && !bit)
                return;
            s.command = (s.command << 1) | bit;
            if (++s.bits < 12)
                return;
            switch (s.command >> 9)
            {
            case 4: // EWDS, WRAL, ERAL, EWEN
                switch ((s.command >> 7) & 3)
                {
                case 0:
                    s.enabled = false;
                    break;
                case 1:
                    return;
                case 2:
                    if (s.enabled)
                        std::fill(eeprom.begin(), eeprom.end(), 0xFF);
                    break;
                case 3:
                    s.enabled = true;
                    break;
                }
                break;
            case 5:
                return; // WRITE
            case 6:
                s.output = false;
                return; // READ: zero inicial
            case 7:
                if (s.enabled)
                    eeprom[s.command & 511] = 0xFF;
                break;
            }
            s.bits = 20;
        }
        else if (s.bits < 20)
        {
            const unsigned address = s.command & 511;
            if ((s.command >> 9) == 6)
            {
                s.output = (eeprom[address] >> (19 - s.bits)) & 1;
                if (++s.bits == 20)
                {
                    s.bits = 12;
                    s.command = 0xC00 | ((address + 1) & 511);
                }
            }
            else
            {
                s.data = (s.data << 1) | bit;
                if (++s.bits == 20 && s.enabled)
                {
                    if ((s.command >> 9) == 5)
                        eeprom[address] = s.data;
                    else
                        std::fill(eeprom.begin(), eeprom.end(), s.data);
                }
            }
        }
    }

    std::vector<uint8_t> Mapper164::getBatteryData() const { return eeprom; }

    bool Mapper164::setBatteryData(const std::vector<uint8_t> &data)
    {
        if (data.size() != eeprom.size())
            return false;
        eeprom = data;
        return true;
    }

    void Mapper164::saveState(std::ostream &os)
    {
        const std::array<uint8_t, 11> fields{low, high, mirror, video, serial.pins, serial.bits,
                                             serial.data, uint8_t(serial.command), uint8_t(serial.command >> 8), serial.enabled, serial.output};
        os.write(reinterpret_cast<const char *>(fields.data()), fields.size());
        for (const auto *memory : {&ram, &eeprom})
            if (!memory->empty())
                os.write(reinterpret_cast<const char *>(memory->data()), memory->size());
    }

    void Mapper164::loadState(std::istream &is)
    {
        std::array<uint8_t, 11> f{};
        is.read(reinterpret_cast<char *>(f.data()), f.size());
        const unsigned command = f[7] | (f[8] << 8);
        const unsigned length = std::min<unsigned>(12, f[5]);
        // READ volta a 12 bits ao passar para o byte seguinte. Apenas WRITE
        // e WRAL acumulam dados, um bit por pulso depois do comando.
        const bool reading = length == 12 && (command >> 9) == 6;
        const bool writing = length == 12 && ((command >> 9) == 5 || (command >> 7) == 17);
        const unsigned dataBits = writing && f[5] <= 20 ? f[5] - 12 : 0;
        if (!is || f[1] > 3 || (f[2] & 127) || f[3] > 7 || (f[4] & ~0x15) || f[5] > 20 ||
            f[9] > 1 || f[10] > 1 || command >= (1u << length) ||
            (length && (!(f[4] & 0x10) || command < (1u << (length - 1)))) ||
            (length == 12 && f[5] < 20 && !reading && !writing) ||
            (reading && f[5] == 20) || (!reading && !f[10]) || f[6] >= (1u << dataBits) ||
            (eeprom.empty() && (f[4] || f[5] || f[6] || f[9] || !f[10])))
        {
            is.setstate(std::ios::failbit);
            return;
        }
        std::vector<uint8_t> work(ram.size()), saved(eeprom.size());
        for (auto *memory : {&work, &saved})
            if (!memory->empty() && !is.read(reinterpret_cast<char *>(memory->data()), memory->size()))
                return;
        low = f[0];
        high = f[1];
        mirror = f[2];
        video = f[3];
        serial = {f[4], f[5], f[6], uint16_t(command), bool(f[9]), bool(f[10])};
        ram.swap(work);
        eeprom.swap(saved);
    }
}