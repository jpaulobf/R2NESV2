#include "Core/Cartridge/Mappers/Mapper016.h"
#include <cstring>

namespace R2NES::Core
{
    Mapper016::Mapper016(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror, uint8_t submapper, size_t eepromSize)
        : Mapper(prgBanks, chrBanks), initialMirror(mirror), variant(submapper), eeprom(eepromSize, 0xff)
    {
        reset();
    }

    void Mapper016::reset()
    {
        selectPrg(0);
        chr = {0, 1, 2, 3, 4, 5, 6, 7};
        mirroring = initialMirror == MirrorMode::HORIZONTAL ? 1 : 0;
        latch = counter = 0;
        irqEnabled = irqActive = false;
        serial = {};
    }

    void Mapper016::selectPrg(uint8_t bank)
    {
        const uint32_t first = (bank & (nPRGBanks - 1)) * 2;
        const uint32_t last = nPRGBanks * 2 - 1;
        prg = {first, first + 1, last - 1, last};
    }

    MirrorMode Mapper016::getMirrorMode()
    {
        constexpr MirrorMode modes[] = {MirrorMode::VERTICAL, MirrorMode::HORIZONTAL,
                                        MirrorMode::ONESCREEN_LO, MirrorMode::ONESCREEN_HI};
        return modes[mirroring];
    }

    bool Mapper016::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (addr >= 0x8000)
        {
            mapped = (prg[(addr - 0x8000) >> 13] << 13) | (addr & 0x1fff);
            return true;
        }
        if (addr < 0x6000 || eeprom.empty())
            return false;
        // A placa só conduz D4. Os outros bits vêm do barramento da CPU.
        data = (data & 0xef) | (dataLine() ? 0x10 : 0);
        mapped = 0xffffffff;
        return true;
    }

    bool Mapper016::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        mapped = (chr[addr >> 10] << 10) | (addr & 0x3ff);
        return true;
    }

    bool Mapper016::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        // O submapper 0 aceita as duas janelas, cada uma com seu tipo de contador.
        const bool latched = addr >= 0x8000;
        if (addr < 0x6000 || (latched ? variant == 4 : variant != 0 && variant != 4))
            return false;
        mapped = 0xffffffff;
        const unsigned reg = addr & 15;
        if (reg < 8)
            chr[reg] = data & (nCHRBanks * 8 - 1);
        else if (reg == 8)
            selectPrg(data);
        else if (reg == 9)
            mirroring = data & 3;
        else if (reg == 10)
        {
            irqActive = false;
            irqEnabled = (data & 1) != 0;
            if (latched)
                counter = latch;
        }
        else if (reg == 11 || reg == 12)
        {
            auto &target = latched ? latch : counter;
            target = reg == 11 ? (target & 0xff00) | data : (target & 0xff) | (data << 8);
        }
        else if (reg == 13 && latched && !eeprom.empty())
            driveSerial(data & 0xe0);
        return true;
    }

    void Mapper016::tick()
    {
        if (irqEnabled && counter-- == 0)
            irqActive = true;
    }

    bool Mapper016::setBatteryData(const std::vector<uint8_t> &data)
    {
        if (data.size() != eeprom.size())
            return false;
        eeprom = data;
        return true;
    }

    bool Mapper016::dataLine() const
    {
        // D7 libera SDA para leitura. D6 transmite dados, D5 é SCL.
        if (!(serial.lines & 0xc0))
            return false;
        if (serial.phase == Phase::Read)
            return (eeprom[serial.address] & (0x80 >> serial.bits)) != 0;
        if (serial.bits == 9) // ACK do dispositivo, salvo endereço desconhecido.
            return serial.phase == Phase::Control && eeprom.size() == 256 && (serial.shift >> 1) != 0x50;
        return true;
    }

    void Mapper016::receiveByte()
    {
        const uint8_t byte = serial.shift;
        if (serial.phase == Phase::Control)
        {
            // X24C01 recebe o endereço da palavra no lugar do endereço do chip.
            if (eeprom.size() == 128)
            {
                serial.address = byte >> 1;
                serial.phase = (byte & 1) ? Phase::Read : Phase::Write;
            }
            else if ((byte >> 1) != 0x50)
                serial.phase = Phase::Idle;
            else
                serial.phase = (byte & 1) ? Phase::Read : Phase::Address;
        }
        else if (serial.phase == Phase::Address)
        {
            serial.address = byte;
            serial.phase = Phase::Write;
        }
        else
        {
            const unsigned slot = serial.address & 3;
            serial.page[slot] = byte;
            serial.dirty |= 1 << slot;
            serial.address = (serial.address & 0xfc) | ((slot + 1) & 3);
        }
        serial.shift = serial.bits = 0;
    }

    void Mapper016::driveSerial(uint8_t lines)
    {
        const uint8_t old = serial.lines;
        serial.lines = lines;
        const bool sda = (lines & 0xc0) != 0;
        if ((old & lines & 0x20) && sda != ((old & 0xc0) != 0))
        {
            // STOP confirma a página. START repetido conserva o endereço da leitura aleatória.
            if (sda)
                for (unsigned i = 0; i < 4; ++i)
                    if (serial.dirty & (1 << i))
                        eeprom[(serial.address & 0xfc) | i] = serial.page[i];
            serial.phase = sda ? Phase::Idle : Phase::Control;
            serial.shift = serial.bits = serial.dirty = 0;
            return;
        }
        if (!((old ^ lines) & 0x20) || serial.phase == Phase::Idle)
            return;

        if (lines & 0x20)
        {
            if (serial.phase == Phase::MasterAck)
                serial.shift = sda;
            else if (serial.phase != Phase::Read && serial.bits < 8)
            {
                serial.shift = (serial.shift << 1) | sda;
                ++serial.bits;
            }
            return;
        }

        // Só muda a saída na descida de SCL, mantendo o bit estável durante a leitura.
        if (serial.phase == Phase::Read)
        {
            if (++serial.bits == 8)
            {
                serial.address = (serial.address + 1) & (eeprom.size() - 1);
                serial.bits = 0;
                serial.phase = Phase::MasterAck;
            }
        }
        else if (serial.phase == Phase::MasterAck)
            serial.phase = serial.shift ? Phase::Idle : Phase::Read;
        else if (serial.bits == 8)
            serial.bits = 9;
        else if (serial.bits == 9)
            receiveByte();
    }

    void Mapper016::saveState(std::ostream &os)
    {
        os.write("FCG1", 4);
        os.put(variant);
        os.put(static_cast<char>(eeprom.size() / 128));
        os.write(reinterpret_cast<const char *>(chr.data()), chr.size());
        os.put(static_cast<char>(prg[0] / 2));
        os.put(mirroring);
        os.put(irqEnabled | (irqActive << 1));
        for (auto value : {latch, counter})
        {
            os.put(static_cast<char>(value));
            os.put(static_cast<char>(value >> 8));
        }
        if (!eeprom.empty())
        {
            const uint8_t fields[] = {static_cast<uint8_t>(serial.phase), serial.lines, serial.address,
                                      serial.shift, serial.bits, serial.dirty};
            os.write(reinterpret_cast<const char *>(fields), sizeof(fields));
            os.write(reinterpret_cast<const char *>(serial.page.data()), serial.page.size());
            os.write(reinterpret_cast<const char *>(eeprom.data()), eeprom.size());
        }
    }

    void Mapper016::loadState(std::istream &is)
    {
        char tag[4];
        is.read(tag, 4);
        if (!is || std::memcmp(tag, "FCG1", 4) || is.get() != variant || is.get() != int(eeprom.size() / 128))
        {
            is.setstate(std::ios::failbit);
            return;
        }
        decltype(chr) banks{};
        is.read(reinterpret_cast<char *>(banks.data()), banks.size());
        std::array<uint8_t, 7> fields{};
        is.read(reinterpret_cast<char *>(fields.data()), fields.size());
        const auto [bank, mode, flags, latchLo, latchHi, countLo, countHi] = fields;
        if (!is || bank >= nPRGBanks || mode > 3 || flags > 3 || flags == 2)
        {
            is.setstate(std::ios::failbit);
            return;
        }
        for (auto page : banks)
            if (page >= nCHRBanks * 8)
            {
                is.setstate(std::ios::failbit);
                return;
            }

        Serial next;
        std::vector<uint8_t> memory(eeprom.size());
        if (!memory.empty())
        {
            std::array<uint8_t, 6> wire{};
            is.read(reinterpret_cast<char *>(wire.data()), wire.size());
            const auto [phase, lines, address, shift, bits, dirty] = wire;
            next = {static_cast<Phase>(phase), lines, address, shift, bits, dirty};
            if (!is || phase > static_cast<uint8_t>(Phase::MasterAck) || (lines & 0x1f) ||
                address >= memory.size() || bits > 9 || dirty > 15 || (dirty && next.phase != Phase::Write) ||
                (next.phase == Phase::Read && bits > 7) ||
                ((next.phase == Phase::Idle || next.phase == Phase::MasterAck) && bits) ||
                (next.phase == Phase::Address && memory.size() == 128))
            {
                is.setstate(std::ios::failbit);
                return;
            }
            is.read(reinterpret_cast<char *>(next.page.data()), next.page.size());
            is.read(reinterpret_cast<char *>(memory.data()), memory.size());
            if (!is)
                return;
        }
        chr = banks;
        selectPrg(bank);
        mirroring = mode;
        irqEnabled = flags & 1;
        irqActive = flags & 2;
        latch = latchLo | (latchHi << 8);
        counter = countLo | (countHi << 8);
        serial = next;
        eeprom.swap(memory);
    }
}