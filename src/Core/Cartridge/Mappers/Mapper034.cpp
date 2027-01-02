#include "Core/Cartridge/Mappers/Mapper034.h"
#include <stdexcept>

namespace R2NES::Core
{
    bool Mapper034::supports(uint16_t prg, uint16_t chr, MirrorMode mirror, Board board)
    {
        if (mirror != MirrorMode::HORIZONTAL && mirror != MirrorMode::VERTICAL)
            return false;
        switch (board)
        {
        case Board::BNROM:
            return (prg == 2 || prg == 4 || prg == 8) && chr <= 1;
        case Board::NINA:
            return (prg == 2 || prg == 4 || prg == 8) && chr && chr <= 8 && !(chr & (chr - 1));
        case Board::DragonBall:
            return prg == 8 && chr == 4;
        case Board::Titanic:
            return prg == 64 && !chr;
        }
        return false;
    }

    Mapper034::Mapper034(uint16_t prg, uint16_t chr, MirrorMode mirror, Board variant)
        : Mapper(prg, chr), mirrorMode(mirror), board(variant), ram(board == Board::BNROM ? 0 : 8192)
    {
        if (!supports(prg, chr, mirror, board))
            throw std::invalid_argument("Unsupported Mapper 34 configuration");
        reset();
    }

    void Mapper034::reset()
    {
        prgBank = 0;
        chrBank = {0, uint8_t(splitChr())};
    }

    bool Mapper034::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (addr >= 0x8000)
            mapped = prgBank * 0x8000u + (addr & 0x7FFF);
        else if (addr >= 0x6000 && !ram.empty())
        {
            data = ram[addr & 0x1FFF];
            mapped = 0xFFFFFFFF;
        }
        else
            return false;
        return true;
    }

    bool Mapper034::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr >= 0x8000)
        {
            if (board == Board::NINA)
                return false;
            // Só BNROM tem conflito AND, aplicado pelo cartucho antes da escrita.
            prgBank = data & (nPRGBanks / 2 - 1);
        }
        else if (addr >= 0x6000 && !ram.empty())
        {
            // Os registradores NINA compartilham a escrita com a RAM de 8 KiB.
            ram[addr & 0x1FFF] = data;
            if (addr == 0x7FFD && board == Board::NINA)
                prgBank = data & (nPRGBanks / 2 - 1);
            else if (addr >= 0x7FFE && splitChr())
                chrBank[addr & 1] = data & (nCHRBanks * 2 - 1);
        }
        else
            return false;
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper034::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        mapped = splitChr() ? chrBank[addr >> 12] * 0x1000u + (addr & 0xFFF) : addr;
        return true;
    }

    bool Mapper034::ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t, uint32_t)
    {
        if (addr >= 0x2000 || nCHRBanks)
            return false;
        mapped = addr;
        return true;
    }

    std::vector<uint8_t> Mapper034::getBatteryData() const
    {
        return board == Board::Titanic ? ram : std::vector<uint8_t>{};
    }

    bool Mapper034::setBatteryData(const std::vector<uint8_t> &data)
    {
        if (board != Board::Titanic)
            return data.empty();
        if (data.size() != ram.size())
            return false;
        ram = data;
        return true;
    }

    void Mapper034::saveState(std::ostream &os)
    {
        const uint8_t fields[] = {uint8_t(board), prgBank, chrBank[0], chrBank[1]};
        os.write(reinterpret_cast<const char *>(fields), sizeof(fields));
        if (!ram.empty())
            os.write(reinterpret_cast<const char *>(ram.data()), ram.size());
    }

    void Mapper034::loadState(std::istream &is)
    {
        uint8_t fields[4];
        const unsigned chrCount = splitChr() ? nCHRBanks * 2 : 1;
        if (!is.read(reinterpret_cast<char *>(fields), sizeof(fields)) || fields[0] != uint8_t(board) ||
            fields[1] >= nPRGBanks / 2 || fields[2] >= chrCount || fields[3] >= chrCount)
        {
            is.setstate(std::ios::failbit);
            return;
        }
        std::vector<uint8_t> work(ram.size());
        if (!work.empty() && !is.read(reinterpret_cast<char *>(work.data()), work.size()))
            return;
        prgBank = fields[1];
        chrBank = {fields[2], fields[3]};
        ram.swap(work);
    }
}