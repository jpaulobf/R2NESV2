#include "Core/Cartridge/Mappers/Mapper132.h"
#include <stdexcept>

namespace R2NES::Core
{
    bool Mapper132::supports(uint16_t prg, uint16_t chr, MirrorMode mirror)
    {
        return (prg == 1 || prg == 2 || prg == 4) && (chr == 1 || chr == 2 || chr == 4) &&
               (mirror == MirrorMode::HORIZONTAL || mirror == MirrorMode::VERTICAL);
    }

    Mapper132::Mapper132(uint16_t prg, uint16_t chr, MirrorMode mirror)
        : Mapper(prg, chr), mirrorMode(mirror)
    {
        if (!supports(prg, chr, mirror))
            throw std::invalid_argument("Unsupported Mapper 132 configuration");
    }

    bool Mapper132::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (addr >= 0x8000)
        {
            mapped = (((output >> 2) << 15) | (addr & 0x7FFF)) & (nPRGBanks * 0x4000u - 1);
            return true;
        }
        if ((addr & 0xE100) != 0x4100)
            return false;

        // TXC 05-00002-010: V inverte S na leitura. R já foi calculado em $4100.
        data = (data & 0xF0) | ((input & 8) ^ (invert << 3)) | accumulator;
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper132::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr >= 0x8000)
            output = accumulator;
        else
        {
            switch (addr & 0xE103)
            {
            case 0x4100:
                accumulator = (increment ? accumulator + 1 : input ^ (invert ? 7 : 0)) & 7;
                break;
            case 0x4101:
                invert = data & 1;
                break;
            case 0x4102:
                input = data & 15;
                break;
            case 0x4103:
                increment = data & 1;
                break;
            default:
                return false;
            }
        }
        mapped = 0xFFFFFFFF;
        return true;
    }

    bool Mapper132::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        mapped = (output & (nCHRBanks - 1)) * 0x2000u + addr;
        return true;
    }

    void Mapper132::reset()
    {
        input = accumulator = output = invert = increment = 0;
    }

    void Mapper132::saveState(std::ostream &os)
    {
        const uint8_t state[] = {input, accumulator, output, invert, increment};
        os.write(reinterpret_cast<const char *>(state), sizeof(state));
    }

    void Mapper132::loadState(std::istream &is)
    {
        uint8_t state[5];
        if (!is.read(reinterpret_cast<char *>(state), sizeof(state)) ||
            state[0] > 15 || state[1] > 7 || state[2] > 7 || state[3] > 1 || state[4] > 1)
        {
            is.setstate(std::ios::failbit);
            return;
        }
        input = state[0];
        accumulator = state[1];
        output = state[2];
        invert = state[3];
        increment = state[4];
    }
}