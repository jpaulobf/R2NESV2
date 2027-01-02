#include "Core/Cartridge/Mappers/Mapper244.h"
#include <stdexcept>

namespace R2NES::Core
{
    bool Mapper244::supports(uint16_t prg, uint16_t chr, MirrorMode mirror)
    {
        return Mapper011::supports(prg, chr, mirror) && prg >= 2 && chr >= 1 && chr <= 8;
    }

    Mapper244::Mapper244(uint16_t prg, uint16_t chr, MirrorMode mirror)
        : Mapper011(prg, chr, mirror)
    {
        if (!supports(prg, chr, mirror))
            throw std::invalid_argument("Unsupported Mapper 244 configuration");
    }

    bool Mapper244::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr < 0x8000)
            return false;

        // C&E Decathlon: D3 escolhe qual registrador recebe a escrita.
        if (data & 8)
        {
            // Pesos de D0, D1 e D2 nas seis permutações de CHR.
            static constexpr uint8_t weights[6][3] = {
                {1, 2, 4}, {2, 1, 4}, {1, 4, 2}, {4, 1, 2}, {4, 2, 1}, {2, 4, 1}};
            const unsigned mode = (data >> 4) & 7;
            uint8_t bank = 0;
            if (mode >= 6)
                bank = (~data) & 7;
            else
                for (unsigned bit = 0; bit < 3; ++bit)
                    if (data & (1u << bit))
                        bank |= weights[mode][bit];
            selectChrBank(bank);
        }
        else
        {
            // D5 troca as linhas de PRG e D4 inverte ambas.
            uint8_t bank = data & 3;
            if (data & 0x20)
                bank = ((bank & 1) << 1) | (bank >> 1);
            selectPrgBank((data & 0x10) ? bank ^ 3 : bank);
        }
        mapped = 0xFFFFFFFF;
        return true;
    }
}