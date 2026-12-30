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

static Bytes image(unsigned prg = 8, unsigned chr = 16)
{
    Bytes rom(16 + prg * 16384 + chr * 8192);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[7] = 0x40;
    auto base = rom.begin() + 16;
    for (unsigned bank = 0; bank < prg * 2; ++bank)
        std::fill_n(base + bank * 8192, 8192, bank);
    base += prg * 16384;
    for (unsigned bank = 0; bank < chr * 8; ++bank)
        std::fill_n(base + bank * 1024, 1024, bank);
    return rom;
}

static void mapping()
{
    auto nes = std::make_unique<NES>();
    auto cart = std::make_shared<Cartridge>(image());
    check(nes->insertCartridge(cart) && cart->getMapperId() == 64, "RAMBO-1 load");
    nes->reset();
    auto &bus = nes->getBus();
    auto &ppu = nes->getPpu();
    auto reg = [&](int index, int data)
    {
        bus.cpuWrite(0x9ffe, index);
        bus.cpuWrite(0x9fff, data);
    };

    uint8_t v = 0;
    bus.cpuWrite(0xa001, 0x80);
    check(!cart->cpuWrite(0x6000, 0x55, 0) && !cart->cpuRead(0x6000, v), "Unexpected PRG RAM");
    reg(6, 0xf3);
    reg(7, 5);
    reg(0x1f, 9);
    reg(0xe, 11);
    check(bus.cpuRead(0x9fff) == 3 && bus.cpuRead(0xa000) == 5 && bus.cpuRead(0xc000) == 9 &&
              bus.cpuRead(0xffff) == 15,
          "PRG 6/7/F/fixed");
    reg(0, 0x87);
    reg(1, 11);
    reg(8, 24);
    reg(9, 25);
    for (int i = 0; i < 4; ++i)
        reg(i + 2, i + 30);
    for (int mode : {0, 0x80, 0x20, 0xa0})
    {
        bus.cpuWrite(0x8000, mode);
        const std::array<int, 8> expected = mode & 0x20 ? std::array<int, 8>{7, 24, 11, 25, 30, 31, 32, 33}
                                                        : std::array<int, 8>{6, 7, 10, 11, 30, 31, 32, 33};
        for (int i = 0; i < 8; ++i)
        {
            const unsigned addr = (i ^ ((mode & 0x80) ? 4 : 0)) * 1024;
            ppu.ppuWrite(addr, 0xff);
            check(ppu.ppuRead(addr) == expected[i] && bus.ppuPeek(addr + 1023, v, PpuReadContext::Sprite) &&
                      v == expected[i],
                  "CHR mode, write protection or peek");
        }
    }
    bus.cpuWrite(0xbffe, 1);
    ppu.ppuWrite(0x2000, 0x42);
    ppu.ppuWrite(0x2800, 0x55);
    check(ppu.ppuRead(0x2400) == 0x42, "Horizontal mirroring");
    bus.cpuWrite(0xa000, 0);
    bus.cpuWrite(0x8000, 0xe9);
    std::stringstream save;
    check(nes->saveState(save), "Save failed");
    auto mapper = cart->getMapper();
    mapper->reset();
    check(nes->loadState(save), "Load failed");
    check(ppu.ppuRead(0x2400) == 0x55 && ppu.ppuRead(0x1c00) == 25, "Vertical mirroring or CHR restore");
    check(bus.cpuRead(0x8000) == 9 && bus.cpuRead(0xbfff) == 5 && bus.cpuRead(0xdfff) == 3 &&
              bus.cpuRead(0xe000) == 15,
          "Inverted PRG after load");
    bus.cpuWrite(0x8001, 42);
    check(ppu.ppuRead(0x1c00) == 42, "Bank selector lost");

    std::ostringstream raw;
    mapper->saveState(raw);
    mapper->reset();
    for (int fault : {0, 1, 2})
    {
        auto bytes = raw.str();
        if (fault == 0)
            bytes.pop_back();
        else if (fault == 1)
            bytes[0] = 0;
        else
            bytes.back() = 0x80;
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        check(!bad && bus.cpuRead(0x8000) == 0, "Malformed state committed");
    }
}

static void interrupts()
{
    Cartridge cart(image());
    auto write = [&](uint16_t addr, uint8_t v = 0)
    { cart.cpuWrite(addr, v, 0); };
    auto ticks = [&](int n)
    {
        while (n-- > 0)
            cart.tick();
    };
    auto low = [&](int n)
    {
        cart.ppuAddressUpdated(0, 0);
        ticks(n);
    };
    auto high = [&]
    {
        cart.ppuAddressUpdated(0x1000, 0);
        cart.tick();
    };
    auto restore = [&]
    {
        std::stringstream state;
        auto mapper = cart.getMapper();
        mapper->saveState(state);
        mapper->reset();
        mapper->loadState(state);
        check(!state.fail(), "IRQ state failed");
    };

    write(0xc000, 1);
    write(0xc001);
    write(0xe001);
    low(15);
    high();
    low(16);
    high();
    ticks(1);
    check(!cart.getIrqFlag(), "A12 accepted after only 15 low samples");
    write(0xc000);
    low(16);
    write(0xc001);
    low(5);
    high(); // $C001 com filtro saturado descarta esta borda.
    ticks(1);
    check(!cart.getIrqFlag(), "Reset failed to suppress qualified A12");
    write(0xc000, 1);
    low(8);
    write(0xc001);
    restore();
    ticks(8);
    high(); // Primeira borda válida, 1 -> 0.
    ticks(3);
    check(!cart.getIrqFlag(), "A12 filter or premature IRQ");
    low(16);
    uint8_t v = 0;
    cart.ppuPeek(0x1000, v, 0, PpuReadContext::Sprite);
    ticks(2);
    check(!cart.getIrqFlag(), "Peek clocked IRQ");
    high();
    check(!cart.getIrqFlag(), "Missing M2 delay");
    restore();
    ticks(1);
    check(cart.getIrqFlag(), "Lost pending scanline IRQ");
    write(0xffff);
    check(cart.getIrqFlag(), "Enable acknowledged IRQ");
    write(0xfffe);
    check(!cart.getIrqFlag(), "IRQ acknowledge");

    // Rolling Thunder troca o período na própria IRQ, sem escrever $C001.
    write(0xe001);
    write(0xc000, 4);
    restore();
    for (int i = 0; i < 5; ++i)
    {
        low(16);
        high();
        ticks(1);
        check(cart.getIrqFlag() == (i == 4), "IRQ latch sampled at wrong edge");
        if (!i)
            write(0xc000, 1); // A contagem em curso deve manter o período anterior.
    }
    write(0xe000);
    write(0xdfff, 1);
    ticks(1); // M2 da escrita em $C001.
    write(0xe001);
    ticks(6);
    restore();
    ticks(3);
    check(!cart.getIrqFlag(), "Early CPU IRQ");
    ticks(1);
    check(cart.getIrqFlag(), "CPU IRQ after 4*latch + 6");
    write(0xe000);
    write(0xe001);
    ticks(7);
    check(!cart.getIrqFlag(), "CPU period too short");
    ticks(1);
    check(cart.getIrqFlag(), "CPU period too long");
    write(0xe000);
    ticks(4); // O contador continua mesmo com a saída desabilitada.
    write(0xe001);
    ticks(4);
    check(cart.getIrqFlag(), "Counter stopped while disabled");
    write(0xe000);
    write(0xc000);
    write(0xc001);
    write(0xe001);
    high();
    low(32);
    check(!cart.getIrqFlag(), "CPU divider still active");
    high();
    write(0xe000);
    ticks(1);
    check(!cart.getIrqFlag(), "Pending IRQ survived acknowledge");
    write(0xe001);
    low(16);
    high();
    ticks(1);
    check(cart.getIrqFlag(), "Zero latch");
}

static void headers()
{
    auto rom = image(16, 32);
    rom[7] = 0x48;
    Cartridge max(rom);
    check(max.isValid(), "NES 2.0 load");
    max.cpuWrite(0x8000, 2, 0);
    max.cpuWrite(0x8001, 255, 0);
    uint8_t v = 0;
    check(max.ppuRead(0x1000, v, 0) && v == 255, "CHR A17");
    for (auto [index, value] : {std::pair{6, 2}, {6, 4}, {6, 8}, {8, 0x10}, {10, 7}, {11, 7}, {14, 1}, {4, 3}, {5, 3}})
    {
        auto bad = rom;
        bad[index] = value;
        check(!Cartridge(bad).isValid(), "Invalid RAMBO-1 header accepted");
    }
    check(!Cartridge(image(8, 0)).isValid() && !Cartridge(image(8, 64)).isValid() &&
              !Cartridge(image(32, 8)).isValid(),
          "Invalid ROM capacity");
    rom = image();
    rom.pop_back();
    check(!Cartridge(rom).isValid(), "Truncated CHR accepted");
    rom.resize(16 + 0x4000);
    check(!Cartridge(rom).isValid(), "Truncated PRG accepted");
}

int main()
try
{
    mapping();
    interrupts();
    headers();
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}