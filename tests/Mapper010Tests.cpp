#include "Core/Cartridge/Mappers/Mapper010.h"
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

static Bytes image(unsigned prg = 16, unsigned chr = 16)
{
    Bytes rom(16 + prg * 16384 + chr * 8192);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[6] = 0xa0;
    auto base = rom.begin() + 16;
    for (unsigned bank = 0; bank < prg * 2; ++bank)
        std::fill_n(base + bank * 8192, 8192, bank);
    base += prg * 16384;
    for (unsigned bank = 0; bank < chr * 2; ++bank)
        std::fill_n(base + bank * 4096, 4096, bank);
    return rom;
}

static void banking()
{
    for (unsigned prg : {2, 4, 8, 16})
    {
        Cartridge cart(image(prg, 4));
        check(cart.isValid() && cart.getMapperId() == 10, "MMC4 iNES load");
        auto mapper = cart.getMapper();
        check(!cart.cpuWrite(0x9fff, 0xff, 0), "Register below $A000");
        uint8_t v = 0;
        for (unsigned value = 0; value < 256; ++value)
        {
            check(cart.cpuWrite(0xa000 | (value & 1 ? 0xfff : 0), value, 0), "PRG select");
            for (unsigned addr : {0x8000, 0x9fff, 0xa000, 0xbfff, 0xc000, 0xdfff, 0xe000, 0xffff})
            {
                const unsigned bank = addr < 0xc000 ? value & (prg - 1) : prg - 1;
                uint32_t mapped = 0;
                check(mapper->cpuMapRead(addr, mapped, v) && mapped == bank * 16384 + (addr & 0x3fff),
                      "Mapper PRG offset");
                check(cart.cpuRead(addr, v) && v == mapped / 8192, "Direct PRG mismatch");
            }
        }
        cart.cpuWrite(0xcfff, 0xff, 0);
        check(cart.ppuRead(0, v, 0) && v == 7, "Disconnected CHR lines");
        cart.cpuWrite(0x6000, 0x45, 0);
        check(cart.cpuRead(0x6000, v) && v == 0x45 && mapper->getBatteryData().empty(), "Volatile RAM");
    }
}

static void latches()
{
    Mapper010 mapper(16, 16, MirrorMode::VERTICAL);
    uint8_t v = 0;
    uint32_t mapped = 0;
    for (int i = 0; i < 4; ++i)
        mapper.cpuMapWrite(0xbfff + i * 4096, mapped, 0xfc + i, 0);
    auto read = [&](uint16_t addr)
    {
        check(mapper.ppuMapRead(addr, mapped, v, 0), "Pattern read");
        return mapped;
    };
    auto peek = [&](uint16_t addr)
    {
        check(mapper.ppuMapPeek(addr, mapped, v, 0, PpuReadContext::Sprite), "Pattern peek");
        return mapped;
    };
    for (unsigned initial = 0; initial < 4; ++initial)
    {
        const unsigned left = 28 + (initial & 1), right = 30 + (initial >> 1);
        for (unsigned addr = 0; addr < 8192; ++addr)
        {
            read(left == 28 ? 0x0fd8 : 0x0fe8);
            read(right == 30 ? 0x1fd8 : 0x1fe8);
            const unsigned old = (addr < 4096 ? left : right) * 4096 + (addr & 4095);
            check(peek(addr) == old && !mapper.ppuMapWrite(addr, mapped, 0, 0), "CHR write or peek");
            check(read(addr) == old, "Trigger did not return previous bank and original offset");
            const auto low = addr >= 0x0fd8 && addr <= 0x0fdf ? 28 : addr >= 0x0fe8 && addr <= 0x0fef ? 29
                                                                                                      : left;
            const auto high = addr >= 0x1fd8 && addr <= 0x1fdf ? 30 : addr >= 0x1fe8 && addr <= 0x1fef ? 31
                                                                                                       : right;
            check(peek(0) == low * 4096 && peek(4096) == high * 4096, "MMC4 latch range or isolation");
        }
    }
}

static void console()
{
    auto rom = image();
    rom[6] |= 2;
    auto cart = std::make_shared<Cartridge>(rom);
    auto nes = std::make_unique<NES>();
    check(nes->insertCartridge(cart), "Console load");
    nes->reset();
    auto &bus = nes->getBus();
    auto &ppu = nes->getPpu();
    auto mapper = cart->getMapper();
    bus.cpuWrite(0x6000, 0x81);
    bus.cpuWrite(0x7fff, 0x19);
    const auto battery = mapper->getBatteryData();
    check(battery.size() == 8192 && battery.front() == 0x81 && battery.back() == 0x19, "Battery range");
    check(!mapper->setBatteryData(Bytes(8191)) && mapper->getBatteryData() == battery, "Short battery accepted");

    for (int i = 0; i < 4; ++i)
        bus.cpuWrite(0xb000 + i * 4096, 5 + i);
    bus.cpuWrite(0xafff, 14);
    bus.cpuWrite(0xffff, 1);
    ppu.ppuWrite(0x2000, 0x11);
    ppu.ppuWrite(0x2c00, 0x22);
    check(ppu.ppuRead(0x2400) == 0x11 && ppu.ppuRead(0x2800) == 0x22, "Horizontal mirroring");
    bus.cpuWrite(0xf000, 0);
    check(ppu.ppuRead(0x2400) == 0x22 && ppu.ppuRead(0x2800) == 0x11, "Vertical mirroring");
    uint8_t v = 0;
    check(bus.ppuReadSprite(0x0fdf, v) && v == 6 && ppu.ppuRead(0) == 5, "Sprite fetch");
    check(ppu.ppuRead(0x1fd9) == 8 && ppu.ppuRead(0x1000) == 7, "Independent upper latch");
    ppu.getPatternTablePixels(0, 0);
    ppu.getPatternTablePixels(1, 0);
    check(ppu.ppuRead(0) == 5 && ppu.ppuRead(0x1000) == 7, "Viewer changed banks");

    std::stringstream save;
    check(nes->saveState(save), "Save failed");
    mapper->reset();
    check(bus.cpuRead(0x8000) == 0 && bus.cpuRead(0x6000) == 0x81, "Reset or RAM retention");
    bus.cpuWrite(0x6000, 0);
    check(nes->loadState(save) && bus.cpuRead(0x8000) == 28 && bus.cpuRead(0xbfff) == 29 &&
              ppu.ppuRead(0) == 5 && ppu.ppuRead(0x1000) == 7 && ppu.ppuRead(0x2400) == 0x22 &&
              mapper->getBatteryData() == battery,
          "Console state restoration");

    std::ostringstream raw;
    mapper->saveState(raw);
    bus.cpuWrite(0xa000, 3);
    for (int fault : {0, 1, 2})
    {
        auto bytes = raw.str();
        if (fault == 0)
            bytes.pop_back();
        else if (fault == 1)
            bytes[5] = 2;
        else
            bytes.back() = 1;
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        check(!bad && bus.cpuRead(0x8000) == 6, "Invalid mapper state committed");
    }
}

static void headers()
{
    auto rom = image();
    rom[7] = 8;
    rom[10] = 7;
    check(Cartridge(rom).isValid(), "NES 2.0 RAM");
    for (auto [index, value] : {std::pair{6, 0xa8}, {6, 0xa2}, {8, 0x10}, {10, 0}, {10, 6}, {10, 0x70}, {10, 0x77}, {11, 7}, {14, 1}, {4, 3}, {5, 3}, {5, 0}})
    {
        auto bad = rom;
        bad[index] = value;
        check(!Cartridge(bad).isValid(), "Invalid MMC4 header accepted");
    }
    rom[6] = 0xa6;
    rom[10] = 0x70;
    rom.insert(rom.begin() + 16, 512, 0x5a);
    Cartridge trainer(rom);
    uint8_t v = 0;
    check(trainer.isValid() && trainer.cpuRead(0x71ff, v) && v == 0x5a &&
              trainer.getMapper()->getBatteryData().size() == 8192,
          "NES 2.0 NVRAM or trainer");
    check(!Cartridge(image(32, 16)).isValid() && !Cartridge(image(8, 32)).isValid(), "Excess ROM capacity");
    rom = image();
    rom.pop_back();
    check(!Cartridge(rom).isValid(), "Truncated CHR");
    rom.resize(16384);
    check(!Cartridge(rom).isValid(), "Truncated PRG");
}

int main()
try
{
    banking();
    latches();
    console();
    headers();
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}