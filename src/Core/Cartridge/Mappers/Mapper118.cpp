#include "Core/Cartridge/Mappers/Mapper118.h"
#include <cstring>

namespace R2NES::Core
{
    bool Mapper118::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t clock)
    {
        // A saída de espelhamento de $A000 está desconectada. $A001 continua ativo.
        if ((addr & 0xe001) == 0xa000)
        {
            mapped = 0xffffffff;
            return true;
        }
        return Mapper004::cpuMapWrite(addr, mapped, data, clock);
    }

    uint16_t Mapper118::ciramAddress(uint16_t addr) const
    {
        // A seleção do MMC3 usa A10-A12, inclusive em $3000-$3EFF.
        // Leia A17 antes de limitar o banco à capacidade física da CHR-ROM.
        const unsigned bank = chrBankOutput((addr >> 10) & 7);
        return ((bank & 0x80) << 3) | (addr & 0x3ff);
    }

    bool Mapper118::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data, uint32_t clock)
    {
        if (addr < 0x2000 || addr >= 0x3f00)
            return Mapper004::ppuMapRead(addr, mapped, data, clock);
        data = ciram.readRaw(ciramAddress(addr));
        mapped = 0xffffffff;
        return true;
    }

    bool Mapper118::ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t clock)
    {
        if (addr < 0x2000 || addr >= 0x3f00)
            return Mapper004::ppuMapWrite(addr, mapped, data, clock);
        ciram.writeRaw(ciramAddress(addr), data);
        mapped = 0xffffffff;
        return true;
    }

    void Mapper118::saveState(std::ostream &os)
    {
        Mapper004::saveState(os);
        os.write("TXS1", 4);
        ciram.saveState(os);
    }

    void Mapper118::loadState(std::istream &is)
    {
        auto next = *this;
        next.Mapper004::loadState(is);
        char tag[4]{};
        is.read(tag, sizeof(tag));
        next.ciram.loadState(is);
        if (!is || std::memcmp(tag, "TXS1", 4) || next.getMirrorMode() != getMirrorMode())
        {
            is.setstate(std::ios::failbit);
            return;
        }
        *this = next;
    }
}