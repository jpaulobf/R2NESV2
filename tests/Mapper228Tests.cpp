#include "Core/Cartridge/Mappers/Mapper228.h"
#include "TestFixtures.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;

static void check(bool ok, const char *message)
{
    if (!ok)
        throw std::runtime_error(message);
}

static std::vector<uint8_t> makeRom(unsigned prg, unsigned chr, bool nes2)
{
    std::vector<uint8_t> rom(16 + prg * 0x4000 + chr * 0x2000, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = static_cast<uint8_t>(prg);
    rom[5] = static_cast<uint8_t>(chr);
    rom[6] = 0x40;
    rom[7] = static_cast<uint8_t>(0xE0 | (nes2 ? 8 : 0));
    if (nes2 && !chr)
        rom[11] = 7;
    for (unsigned bank = 0; bank < prg; ++bank)
        std::fill_n(rom.begin() + 16 + bank * 0x4000, 0x4000, uint8_t(0x10 + bank));
    for (unsigned bank = 0; bank < chr; ++bank)
        std::fill_n(rom.begin() + 16 + prg * 0x4000 + bank * 0x2000, 0x2000, uint8_t(0x40 + bank));
    return rom;
}

static void banking(unsigned prg, unsigned chr, bool nes2)
{
    FixtureCartridge cart(makeRom(prg, chr, nes2));
    check(cart.isValid() && cart.getMapperId() == 228, "Mapper 228 rejected");
    uint8_t data = 0;
    for (uint16_t addr : {0x4020, 0x4023, 0x5FFF, 0x6000, 0x7FFF})
        check(!cart.cpuWrite(addr, 1, 0) && !cart.cpuRead(addr, data), "Unexpected cartridge RAM");

    for (unsigned address = 0x8000; address <= 0xFFFF; ++address)
    {
        const unsigned chip = (address >> 11) & 3;
        const unsigned bank = (address >> 6) & 31;
        const bool open = prg == 96 && chip == 2;
        for (unsigned low = 0; low < 4; ++low)
        {
            check(cart.cpuWrite(address, uint8_t(0xFC | low), 0), "Register write");
            check(cart.getMirrorMode() == (address & 0x2000 ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL),
                  "Mirroring");
            for (uint16_t addr : {0x8000, 0xBFFF, 0xC000, 0xFFFF})
            {
                const unsigned base = prg == 16 ? 0 : (chip == 3 ? 64 : chip * 32);
                const unsigned page = (address & 32) ? bank : (bank / 2 * 2 + (addr >= 0xC000));
                data = 0xA5;
                const bool driven = cart.cpuRead(addr, data);
                check(open ? !driven && data == 0xA5 : driven && data == 0x10 + base + page % prg, "PRG bank");
            }
            const unsigned tiles = ((address % 16) * 4 + low) % chr;
            check(cart.ppuRead(0, data, 0) && data == 0x40 + tiles &&
                      cart.ppuPeek(0x1FFF, data, 0) && data == 0x40 + tiles,
                  "CHR bank");
        }
    }
    check(!cart.ppuWrite(0, 0, 0) && !cart.ppuRead(0x2000, data, 0), "CHR ROM bounds");
}

static void states()
{
    FixtureNES nes("");
    auto cart = std::make_shared<FixtureCartridge>(makeRom(96, 64, true));
    check(nes.insertCartridge(cart), "Action 52 fixture");
    auto &bus = nes.getBus();
    bus.cpuWrite(0x9000, 0);
    bus.cpuWrite(0, 0xAB);
    check(bus.cpuRead(0x8000) == 0xAB && bus.cpuRead(0xFFFF, true) == 0xAB, "Open bus on chip 2");
    bus.cpuWrite(0xFFFF, 3);
    std::stringstream state;
    check(nes.saveState(state), "Save failed");
    nes.reset();
    check(bus.cpuRead(0x8000) == 0x10 && bus.cpuRead(0xFFFF) == 0x11 &&
              nes.getPpu().ppuRead(0) == 0x40 && cart->getMirrorMode() == MirrorMode::VERTICAL,
          "Reset");
    check(nes.loadState(state) && bus.cpuRead(0x8000) == 0x6F && bus.cpuRead(0xFFFF) == 0x6F &&
              nes.getPpu().ppuRead(0) == 0x7F && cart->getMirrorMode() == MirrorMode::HORIZONTAL,
          "Restore");
    for (auto bytes : {std::string(2, 0), std::string("\x80\0\0", 3), std::string("\0\x40\0", 3),
                       std::string("\0\0\4", 3)})
    {
        std::stringstream bad(bytes);
        cart->getMapper()->loadState(bad);
        check(bad.fail() && bus.cpuRead(0x8000) == 0x6F && nes.getPpu().ppuRead(0) == 0x7F,
              "Malformed state changed banks");
    }
}

int main()
{
    for (bool nes2 : {false, true})
    {
        banking(16, 16, nes2);
        banking(96, 64, nes2);
        check(!FixtureCartridge(makeRom(16, 0, nes2)).isValid(), "CHR RAM accepted");
        check(!FixtureCartridge(makeRom(95, 64, nes2)).isValid(), "Invalid PRG size");
        auto rom = makeRom(16, 16, nes2);
        for (int flag : {2, 4, 8})
        {
            rom[6] = 0x40 | flag;
            check(!FixtureCartridge(rom).isValid(), "Invalid flag");
        }
        rom[6] = 0x40;
        rom.pop_back();
        check(!FixtureCartridge(rom).isValid(), "Truncated CHR");
    }
    for (int field : {8, 10, 11, 14})
    {
        auto rom = makeRom(16, 16, true);
        rom[field] = field == 8 ? 0x10 : 1;
        check(!FixtureCartridge(rom).isValid(), "Unsupported NES 2.0 layout");
    }
    states();
}