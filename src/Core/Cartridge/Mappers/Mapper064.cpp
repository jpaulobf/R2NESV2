#include "Core/Cartridge/Mappers/Mapper064.h"
#include <algorithm>
#include <cstring>

namespace R2NES::Core
{
    Mapper064::Mapper064(uint16_t prgBanks, uint16_t chrBanks, MirrorMode mirror)
        : Mapper(prgBanks, chrBanks), initialMirror(mirror)
    {
        reset();
    }

    void Mapper064::reset()
    {
        // Os bancos comutáveis são indefinidos ao ligar. Usamos um mapa inicial determinístico.
        regs = {0, 2, 4, 5, 6, 7, 0, 1, 1, 3};
        regs[15] = nPRGBanks * 2 - 2;
        select = 0;
        horizontal = initialMirror == MirrorMode::HORIZONTAL;
        latch = 0xff;
        counter = lowM2 = cpuDivider = 0;
        reloadPending = true;
        a12High = irqEnabled = irqPending = irqActive = false;
        updateBanks();
    }

    void Mapper064::updateBanks()
    {
        const uint32_t last = nPRGBanks * 2 - 1;
        prg = {regs[6] & last, regs[7] & last, regs[15] & last, last};
        if (select & 0x40)
            std::swap(prg[0], prg[2]);

        const unsigned base = (select & 0x80) ? 4 : 0;
        const unsigned mask = nCHRBanks * 8 - 1;
        for (unsigned i = 0; i < 2; ++i)
        {
            // K=0 ignora o bit 0 de R0/R1 sem perdê-lo ao voltar a K=1.
            const bool split = (select & 0x20) != 0;
            chr[base + 2 * i] = (split ? regs[i] : regs[i] & 0xfe) & mask;
            chr[base + 2 * i + 1] = (split ? regs[8 + i] : regs[i] | 1) & mask;
        }
        for (unsigned i = 0; i < 4; ++i)
            chr[(base ^ 4) + i] = regs[2 + i] & mask;
    }

    bool Mapper064::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &)
    {
        if (addr < 0x8000)
            return false;
        mapped = (prg[(addr - 0x8000) >> 13] << 13) | (addr & 0x1fff);
        return true;
    }

    bool Mapper064::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &, uint32_t)
    {
        if (addr >= 0x2000)
            return false;
        mapped = (chr[addr >> 10] << 10) | (addr & 0x3ff);
        return true;
    }

    bool Mapper064::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr < 0x8000)
            return false;
        mapped = 0xffffffff;
        switch (addr & 0xe001)
        {
        case 0x8000:
            select = data & 0xef;
            updateBanks();
            break;
        case 0x8001:
        {
            const unsigned index = select & 15;
            if (index <= 9 || index == 15)
            {
                regs[index] = data;
                updateBanks();
            }
            break;
        }
        case 0xa000:
            horizontal = (data & 1) != 0;
            break;
        case 0xc000:
            latch = data;
            break;
        case 0xc001:
            counter = 0;
            reloadPending = true;
            if (lowM2 == qualified)
                lowM2 = hold;
            // tick() inclui o ciclo da escrita. Primeira IRQ após 4*latch + 6 ciclos,
            // contando o atraso de uma borda M2 entre o contador e a saída.
            cpuDivider = (data & 1) ? 6 : 0;
            break;
        case 0xe000:
            irqEnabled = irqPending = irqActive = false;
            break;
        case 0xe001:
            irqEnabled = true;
            break;
        }
        return true;
    }

    void Mapper064::clockCounter()
    {
        // Rolling Thunder grava $C000 dentro da IRQ sem passar por $C001.
        // A recarga deve observar o latch até a próxima borda qualificada.
        // https://forums.nesdev.org/viewtopic.php?start=90&t=19565
        if (reloadPending)
        {
            counter = latch;
            reloadPending = false;
        }
        if (counter)
            --counter;
        else
        {
            reloadPending = true;
            irqPending = irqEnabled && !irqActive;
        }
    }

    void Mapper064::tick()
    {
        if (irqPending)
        {
            irqActive = true;
            irqPending = false;
        }

        // O chip amostra A12 na borda de descida de M2. $C001 só invalida
        // o período baixo se já tiver atingido 16 amostras consecutivas.
        // https://forums.nesdev.org/viewtopic.php?p=245904
        if (a12High)
        {
            if (!cpuDivider && lowM2 == qualified)
                clockCounter();
            lowM2 = 0;
        }
        else if (lowM2 < qualified)
            ++lowM2;

        if (cpuDivider && --cpuDivider == 0)
        {
            cpuDivider = 4;
            clockCounter();
        }
    }

    void Mapper064::saveState(std::ostream &os)
    {
        const uint8_t flags = horizontal | (a12High << 1) | (irqEnabled << 2) | (irqPending << 3) |
                              (irqActive << 4) | (reloadPending << 5);
        const uint8_t state[] = {select, latch, counter, lowM2, cpuDivider, flags};
        os.write("RB01", 4);
        os.write(reinterpret_cast<const char *>(regs.data()), regs.size());
        os.write(reinterpret_cast<const char *>(state), sizeof(state));
    }

    void Mapper064::loadState(std::istream &is)
    {
        char tag[4];
        std::array<uint8_t, 16> banks{};
        std::array<uint8_t, 6> state{};
        is.read(tag, sizeof(tag));
        is.read(reinterpret_cast<char *>(banks.data()), banks.size());
        is.read(reinterpret_cast<char *>(state.data()), state.size());
        const auto [sel, reload, count, low, divider, flags] = state;
        if (!is || std::memcmp(tag, "RB01", 4) || (sel & 0x10) || low > hold || divider > 6 ||
            (flags & 0xc0) || ((flags & 0x20) && count) || ((flags & 0x18) && !(flags & 4)) ||
            (flags & 0x18) == 0x18 ||
            std::any_of(banks.begin() + 10, banks.begin() + 15, [](uint8_t v)
                        { return v != 0; }))
        {
            is.setstate(std::ios::failbit);
            return;
        }
        regs = banks;
        select = sel;
        latch = reload;
        counter = count;
        lowM2 = low;
        cpuDivider = divider;
        horizontal = flags & 1;
        a12High = flags & 2;
        irqEnabled = flags & 4;
        irqPending = flags & 8;
        irqActive = flags & 16;
        reloadPending = flags & 32;
        updateBanks();
    }
}