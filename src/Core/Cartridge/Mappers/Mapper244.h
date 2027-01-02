#pragma once
#include "Core/Cartridge/Mappers/Mapper011.h"

namespace R2NES::Core
{
    class Mapper244 final : public Mapper011
    {
    public:
        Mapper244(uint16_t prg, uint16_t chr, MirrorMode mirror);
        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror);
        bool cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t) override;
    };
}