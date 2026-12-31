#include "Core/Cartridge/Mappers/Mapper099.h"

namespace R2NES::Core
{
    Mapper099::Mapper099(uint16_t pages, uint16_t chrBanks, bool hasRam, Peer peer)
        : Mapper((pages + 1) / 2, chrBanks), prgPages(pages), peer(peer),
          ram(hasRam || peer != Peer::None ? 2048 : 0) {}

    bool Mapper099::cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data)
    {
        if (addr < 0x8000)
        {
            if (addr < 0x6000 || ram.empty())
                return false;
            data = ram[addr & 0x7FF];
            mapped = UINT32_MAX;
            return true;
        }

        // ROMs menores terminam em $FFFF. Soquetes vazios não espelham a ROM.
        const uint32_t start = prgPages < 4 ? 0x10000u - prgPages * 0x2000u : 0x8000u;
        if (addr < start)
            return false;
        mapped = addr - start;
        // Vs. Gumshoe: a quinta página substitui apenas $8000-$9FFF.
        if (prgPages == 5 && bank && addr < 0xA000)
            mapped += 0x8000;
        return true;
    }

    bool Mapper099::cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (addr == 0x4016)
        {
            // Este dump de Baseball contém só uma imagem CHR de 8 KiB.
            bank = peer == Peer::Baseball ? 0 : (data >> 2) & 1;
            const bool released = peer != Peer::None && !(data & 2);
            if (released && !grant)
                respondToRelease();
            grant = released;
            return false; // O Bus ainda precisa entregar D0 aos controles.
        }
        if (addr < 0x6000 || addr >= 0x8000 || ram.empty())
            return false;
        ram[addr & 0x7FF] = data;
        mapped = UINT32_MAX;
        return true;
    }

    // Aproximação para dumps sem a segunda CPU. Ao liberar a RAM via OUT1,
    // a CPU local recebe as respostas do parceiro e uma IRQ até retomar o acesso.
    void Mapper099::respondToRelease()
    {
        if (peer == Peer::BalloonFight)
        {
            // Confirma inicialização, troca de DIP switches e sincronização de quadro.
            if (ram[0x220] == 0x55)
                ram[0x220] = 0xAA;
            if (ram[0xFF] == 0x11)
                ram[0xFF] = 0x88;
            if (ram[0] == 0x55)
                ram[0] = 0xAA;
        }
        else if (peer == Peer::Baseball)
        {
            // O NMI publica oito bytes locais em $602D. O outro lado devolve
            // os dois conjuntos intercalados em $6035 e confirma o quadro.
            if (ram[0x0A])
            {
                for (unsigned i = 0; i < 8; ++i)
                    ram[0x35 + 2 * i] = ram[0x2D + i];
                // Sem outro jogador, sinaliza prontidão após ~3 s no convite.
                if (!ram[0x31])
                    waitFrames = 0;
                else if (waitFrames < DemoDelay)
                    ++waitFrames;
                ram[0x3E] = waitFrames == DemoDelay;
                ram[0x0A] = 0;
            }
            ram[9] |= 0x80;
        }
    }

    static bool isExtraVram(uint16_t addr)
    {
        return addr >= 0x2000 && addr < 0x3F00 && (addr & 0x0800);
    }

    bool Mapper099::ppuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data, uint32_t)
    {
        if (isExtraVram(addr))
        {
            data = extraVram[addr & 0x7FF];
            mapped = UINT32_MAX;
            return true;
        }
        if (addr >= 0x2000 || bank >= nCHRBanks)
            return false;
        mapped = bank * 0x2000u + addr;
        return true;
    }

    bool Mapper099::ppuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data, uint32_t)
    {
        if (!isExtraVram(addr))
            return false;
        extraVram[addr & 0x7FF] = data;
        mapped = UINT32_MAX;
        return true;
    }

    void Mapper099::saveState(std::ostream &os)
    {
        os.put(static_cast<char>(bank));
        if (peer != Peer::None)
        {
            os.put(grant ? 1 : 0);
            os.put(static_cast<char>(waitFrames));
        }
        os.write(reinterpret_cast<const char *>(extraVram.data()), extraVram.size());
        if (!ram.empty())
            os.write(reinterpret_cast<const char *>(ram.data()), ram.size());
    }

    void Mapper099::loadState(std::istream &is)
    {
        const int selected = is.get();
        const int irq = peer != Peer::None ? is.get() : 0;
        const int frames = peer != Peer::None ? is.get() : 0;
        if (!is || selected > (peer == Peer::Baseball ? 0 : 1) || irq > 1 ||
            frames > (peer == Peer::Baseball ? DemoDelay : 0))
        {
            is.setstate(std::ios::failbit);
            return;
        }
        auto vramCopy = extraVram;
        auto ramCopy = ram;
        is.read(reinterpret_cast<char *>(vramCopy.data()), vramCopy.size());
        if (!ramCopy.empty())
            is.read(reinterpret_cast<char *>(ramCopy.data()), ramCopy.size());
        if (is)
        {
            bank = static_cast<uint8_t>(selected);
            grant = irq != 0;
            waitFrames = static_cast<uint8_t>(frames);
            extraVram = vramCopy;
            ram.swap(ramCopy);
        }
    }
}