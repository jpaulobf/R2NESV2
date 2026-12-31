#include "Core/Cartridge/Mappers/Mapper015.h"
#include <stdexcept>

namespace R2NES::Core
{
    bool Mapper015::supports(uint16_t prg, uint16_t chr, MirrorMode mirror)
    {
        return prg && prg <= 64 && !(prg & (prg - 1)) && chr == 0 &&
               (mirror == MirrorMode::HORIZONTAL || mirror == MirrorMode::VERTICAL);
    }

    Mapper015::Mapper015(uint16_t prg, uint16_t chr, MirrorMode mirror, Board board)
        : Mapper(prg, chr), ram(board == Board::Original ? 0 : 8192),
          battery(board == Board::Battery || board == Board::PhantasyStar2), board(board)
    {
        if (!supports(prg, chr, mirror))
            throw std::invalid_argument("Unsupported Mapper 15 configuration");
    }

    bool Mapper015::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (!ram.empty() && addr >= 0x6000 && addr < 0x8000)
        {
            data = ram[addr - 0x6000];
            mapped = 0xFFFFFFFF;
            return true;
        }
        if (addr < 0x8000)
            return false;

        unsigned bank = latch & 0x3F;
        unsigned offset = addr & 0x3FFF;
        switch (mode)
        {
        case 0: // 32 KiB alinhados, A14 vem da CPU.
            bank = (bank & ~1u) | ((addr >> 14) & 1);
            break;
        case 1: // Último banco de 16 KiB do bloco de 128 KiB em $C000.
            if (addr >= 0xC000)
                bank |= 7;
            break;
        case 2: // A13 vem do bit 7 do latch nas quatro janelas de 8 KiB.
            offset = (addr & 0x1FFF) | ((latch & 0x80) << 6);
            break;
        case 3: // 16 KiB espelhados.
            break;
        }
        mapped = (bank & (nPRGBanks - 1)) * 0x4000 + offset;
        return true;
    }

    bool Mapper015::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (!ram.empty() && addr >= 0x6000 && addr < 0x8000)
        {
            ram[addr - 0x6000] = data;
            mapped = 0xFFFFFFFF;
            return true;
        }
        if (addr < 0x8000)
            return false;
        // Em $9550, o hack de Phantasy Star 2 ainda seleciona o espelhamento
        // por A1. Trocar o banco aqui interromperia a execução em $955B.
        if (board == Board::PhantasyStar2 && (addr == 0x80F9 || addr == 0x80FB))
        {
            latch = (latch & ~0x40) | ((addr & 2) << 5);
            mapped = 0xFFFFFFFF;
            return true;
        }
        mode = addr & 3;
        latch = data;
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper015::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        mapped = addr;
        return true;
    }

    bool Mapper015::ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        mapped = (!ram.empty() || mode == 1 || mode == 2) ? addr : 0xFFFFFFFF;
        return true;
    }

    MirrorMode Mapper015::getMirrorMode()
    {
        return (latch & 0x40) ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL;
    }

    std::vector<uint8_t> Mapper015::getBatteryData() const
    {
        return battery ? ram : std::vector<uint8_t>{};
    }

    bool Mapper015::setBatteryData(const std::vector<uint8_t> &data)
    {
        if (!battery)
            return data.empty();
        if (data.size() != ram.size())
            return false;
        ram = data;
        return true;
    }

    void Mapper015::reset()
    {
        mode = latch = 0;
    }

    void Mapper015::saveState(std::ostream &os)
    {
        os.put(char(mode));
        os.put(char(latch));
        if (!ram.empty())
            os.write(reinterpret_cast<const char *>(ram.data()), ram.size());
    }

    void Mapper015::loadState(std::istream &is)
    {
        const int savedMode = is.get();
        const int savedLatch = is.get();
        if (!is || savedMode > 3)
        {
            is.setstate(std::ios::failbit);
            return;
        }
        if (!ram.empty())
        {
            std::vector<uint8_t> savedRam(ram.size());
            if (!is.read(reinterpret_cast<char *>(savedRam.data()), savedRam.size()))
                return;
            ram.swap(savedRam);
        }
        mode = uint8_t(savedMode);
        latch = uint8_t(savedLatch);
    }
}