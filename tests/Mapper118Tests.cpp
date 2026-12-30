#include "Core/NES.h"
#include <algorithm>
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;
using Bytes = std::vector<uint8_t>;

static void check(bool result, const char *why)
{
    if (!result)
        throw std::runtime_error(why);
}

static Bytes image(unsigned chr = 16)
{
    Bytes rom(16 + 8 * 0x4000 + chr * 0x2000);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = 8;
    rom[5] = chr;
    rom[6] = 0x62; // Mapper 118, iNES com bateria.
    rom[7] = 0x70;
    auto base = rom.begin() + 16;
    for (unsigned bank = 0; bank < 16; ++bank)
        std::fill_n(base + bank * 8192, 8192, bank);
    base += 16 * 8192;
    for (unsigned bank = 0; bank < chr * 8; ++bank)
        std::fill_n(base + bank * 1024, 1024, bank);
    return rom;
}

static void mapping(unsigned chr)
{
    auto nes = std::make_unique<NES>();
    auto cart = std::make_shared<Cartridge>(image(chr));
    check(nes->insertCartridge(cart) && cart->getMapperId() == 118, "TxSROM load");
    nes->reset();
    auto &bus = nes->getBus();
    auto &ppu = nes->getPpu();
    auto &vram = ppu.getVram();
    auto reg = [&](int index, int data)
    {
        bus.cpuWrite(0x9ffe, index);
        bus.cpuWrite(0x9fff, data);
    };

    // Páginas físicas distintas, inclusive nos atributos.
    for (unsigned page = 0; page < 2; ++page)
    {
        vram.writeRaw(page * 1024, 0x40 + page);
        vram.writeRaw(page * 1024 + 0x3ff, 0xd0 + page);
    }
    const auto verify = [&](unsigned pattern)
    {
        for (int nt = 0; nt < 4; ++nt)
        {
            const unsigned addr = 0x2000 + nt * 1024;
            const unsigned bit = (pattern >> nt) & 1;
            uint8_t peek = 0;
            check(ppu.ppuRead(addr) == 0x40 + bit && ppu.ppuRead(addr + 0x3ff) == 0xd0 + bit &&
                      bus.ppuPeek(addr, peek) && peek == 0x40 + bit,
                  "CIRAM page selection");
            ppu.ppuWrite(addr + 7, 0xa0 + nt);
            check(vram.readRaw(bit * 1024 + 7) == 0xa0 + nt, "CIRAM write or viewer");
        }
    };
    verify(0);
    for (unsigned bits = 0; bits < 4; ++bits)
    {
        reg(0, 0x07 | ((bits & 1) << 7));
        reg(1, 0x0b | ((bits & 2) << 6));
        verify((bits & 1 ? 3 : 0) | (bits & 2 ? 12 : 0));
    }
    reg(0, 0x87);
    reg(1, 0x0b);
    verify(3);
    const int first = chr == 32 ? 0x86 : 6;
    check(ppu.ppuRead(0) == first && ppu.ppuRead(0x7ff) == first + 1 &&
              ppu.ppuRead(0x800) == 10,
          "2 KiB CHR alignment or A17");
    for (unsigned pattern = 0; pattern < 16; ++pattern)
    {
        for (unsigned i = 0; i < 4; ++i)
            reg(2 + i, (0x20 + i) | (((pattern >> i) & 1) << 7));
        verify(3);
        // $8000 sozinho troca a metade que controla a CIRAM.
        bus.cpuWrite(0x8000, 0x80);
        verify(pattern);
        bus.cpuWrite(0xa000, 0);
        bus.cpuWrite(0xbffe, 1);
        verify(pattern);
        for (unsigned i = 0; i < 4; ++i)
        {
            const unsigned bank = 0x20 + i + ((chr == 32 && (pattern & (1u << i))) ? 128 : 0);
            uint8_t v = 0;
            ppu.ppuWrite(i * 1024, 0xff);
            check(ppu.ppuRead(i * 1024) == bank &&
                      bus.ppuPeek(i * 1024, v, PpuReadContext::Sprite) && v == bank,
                  "1 KiB CHR or peek");
        }
        // A13 é ignorada pela seleção CHR, e A12 continua selecionando a outra metade.
        check(ppu.ppuRead(0x3000) == 0x41 && ppu.ppuRead(0x3800) == 0x40, "High PPU address wiring");
        bus.cpuWrite(0x8000, 0);
        verify(3);
    }
    ppu.ppuWrite(0x3f00, 0x2a);
    check(ppu.ppuRead(0x3f00) == 0x2a, "Palette intercepted");
    reg(0x82, 0x04);
    verify(14);
    reg(0xc6, 5);
    check(bus.cpuRead(0x8000) == 14 && bus.cpuRead(0xc000) == 5 && bus.cpuRead(0xffff) == 15, "PRG mode");
    bus.cpuWrite(0xa001, 0x80);
    bus.cpuWrite(0x6000, 0x34);
    bus.cpuWrite(0xbfff, 0xc0);
    bus.cpuWrite(0x6000, 0x56);
    auto mapper = cart->getMapper();
    const auto battery = mapper->getBatteryData();
    check(bus.cpuRead(0x6000) == 0x34 && battery.size() == 8192 && battery.front() == 0x34, "PRG RAM protection");

    bus.cpuWrite(0xc000, 1);
    bus.cpuWrite(0xc001, 0);
    bus.cpuWrite(0xe001, 0);
    auto edge = [&]
    {
        cart->ppuAddressUpdated(0x2000, 0);
        for (int i = 0; i < 3; ++i)
            cart->tick();
        cart->ppuAddressUpdated(0x1000, 0);
    };
    edge();
    check(!cart->getIrqFlag(), "IRQ before second edge");
    std::stringstream save;
    check(nes->saveState(save), "Save failed");
    mapper->reset();
    vram.writeRaw(0, 0);
    check(nes->loadState(save), "Load failed");
    verify(14);
    check(bus.cpuRead(0xc000) == 5 && bus.cpuRead(0x6000) == 0x34, "PRG after load");
    edge();
    check(cart->getIrqFlag(), "Missing MMC3 IRQ after load");
    bus.cpuWrite(0xe000, 0);
    check(!cart->getIrqFlag(), "IRQ acknowledge");

    std::ostringstream raw;
    mapper->saveState(raw);
    mapper->reset();
    vram.writeRaw(0, 0x71);
    for (int fault : {0, 1, 2})
    {
        std::string bytes = raw.str();
        if (fault == 0)
            bytes.pop_back();
        else if (fault == 1)
            bytes[bytes.size() - 2048 - 1] ^= 1;
        else
            bytes[0] = 8;
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        check(!bad && bus.cpuRead(0x8000) == 0 && ppu.ppuRead(0x2000) == 0x71, "Malformed state committed");
    }
}

static void headers()
{
    auto rom = image(32);
    rom[6] = 0x60;
    rom[7] = 0x78;
    Cartridge tls(rom);
    uint8_t v = 0;
    check(tls.isValid() && !tls.cpuRead(0x6000, v) && tls.getMapper()->getBatteryData().empty(), "TLSROM without RAM");
    for (auto [index, value] : {std::pair{6, 0x68}, {6, 0x64}, {6, 0x62}, {8, 0x10}, {10, 8}, {10, 0x77}, {11, 7}, {14, 1}, {4, 3}, {5, 3}})
    {
        auto bad = rom;
        bad[index] = value;
        check(!Cartridge(bad).isValid(), "Invalid TxSROM header accepted");
    }
    rom[6] = 0x66;
    rom[10] = 0x70;
    rom.insert(rom.begin() + 16, 512, 0xa5);
    Cartridge tks(rom);
    check(tks.isValid() && tks.cpuRead(0x71ff, v) && v == 0xa5 &&
              tks.getMapper()->getBatteryData().size() == 8192,
          "TKSROM trainer or battery");
    check(!Cartridge(image(0)).isValid() && !Cartridge(image(64)).isValid(), "Invalid CHR capacity");
    rom = image();
    rom.pop_back();
    check(!Cartridge(rom).isValid(), "Truncated CHR accepted");
    rom.resize(16 + 0x4000);
    check(!Cartridge(rom).isValid(), "Truncated PRG accepted");
}

int main()
try
{
    mapping(16);
    mapping(32);
    headers();
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}