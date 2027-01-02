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

static Bytes image(unsigned prg = 4, unsigned chr = 4)
{
    Bytes rom(16);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[6] = 0x41;
    rom[7] = 0x80;
    for (unsigned i = 0; i < prg; ++i)
        rom.insert(rom.end(), 0x4000, 0x10 + i);
    for (unsigned i = 0; i < chr; ++i)
        rom.insert(rom.end(), 0x2000, 0x20 + i);
    return rom;
}

static void banks()
{
    for (unsigned prg : {1, 2, 4})
        for (unsigned chr : {1, 2, 4})
        {
            Cartridge cart(image(prg, chr));
            check(cart.isValid() && cart.getMapperId() == 132 && cart.getMirrorMode() == MirrorMode::VERTICAL, "iNES");
            uint8_t d = 0;
            check(!cart.cpuWrite(0x6000, 1, 0) && !cart.cpuRead(0x6100, d), "PRG RAM");
            check(!cart.ppuWrite(0, 1, 0), "CHR ROM");
            for (unsigned i = 0; i < 8; ++i)
            {
                check(cart.cpuWrite(0x5FFE, i, 0) && cart.cpuWrite(0x5FFC, 0, 0), "register mirrors");
                check(cart.cpuWrite(0xFFFF, ~i, 0), "output");
                const unsigned base = (i >> 2) * 2;
                check(cart.cpuRead(0x8000, d) && d == 0x10 + base % prg, "PRG low");
                check(cart.cpuRead(0xFFFF, d) && d == 0x10 + (base + 1) % prg, "PRG high");
                check(cart.ppuRead(0x1FFF, d, 0) && d == 0x20 + i % chr, "CHR");
            }
        }
}

static void registers()
{
    auto nes = std::make_unique<NES>();
    auto cart = std::make_shared<Cartridge>(image());
    check(nes->insertCartridge(cart), "insert");
    nes->reset();
    auto &bus = nes->getBus();
    bus.cpuWrite(0x4102, 0xAE);
    check(bus.cpuRead(0x5FFF) == 0xA8, "S immediate, P pending, open bus");
    bus.cpuWrite(0x4100, 0);
    check(bus.cpuRead(0x4101) == 14 && bus.cpuRead(0x8000) == 0x10, "R pending");
    bus.cpuWrite(0x8000, 0);
    bus.cpuWrite(0x4101, 1);
    check(bus.cpuRead(0x4100) == 6, "V inverts S");
    bus.cpuWrite(0x4100, 0);
    check(bus.cpuRead(0x4100) == 1, "inverted transfer");
    bus.cpuWrite(0x4103, 1);
    bus.cpuWrite(0x4100, 0);
    check(bus.cpuRead(0x4100) == 2, "increment priority");
    auto mapper = cart->getMapper();
    std::stringstream saved;
    mapper->saveState(saved);
    mapper->reset();
    check(bus.cpuRead(0x8000) == 0x10 && (bus.cpuRead(0x4100) & 15) == 0, "reset");
    mapper->loadState(saved);
    uint8_t d = 0;
    check(saved && bus.cpuRead(0x8000) == 0x12 && cart->ppuRead(0, d, 0) && d == 0x22, "saved output");
    for (size_t i = 0; i <= saved.str().size(); ++i)
    {
        auto bytes = saved.str();
        if (i == bytes.size())
            bytes.pop_back();
        else
            bytes[i] = 0x7F;
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        std::ostringstream after;
        mapper->saveState(after);
        check(bad.fail() && after.str() == saved.str(), "invalid state changed mapper");
    }
    for (int i = 0; i < 6; ++i)
        bus.cpuWrite(0x4100, 0);
    check(bus.cpuRead(0x4100) == 0, "increment wrap");
    bus.cpuWrite(0x4103, 0);
    bus.cpuWrite(0x4100, 0);
    bus.cpuWrite(0x8000, 0);
    check(cart->ppuRead(0, d, 0) && d == 0x21, "saved P and V");
    check(!cart->cpuWrite(0x4202, 1, 0) && !cart->cpuRead(0x4200, d), "address decode");
}

static void formats()
{
    auto rom = image();
    rom[7] |= 8;
    check(Cartridge(rom).isValid(), "NES 2.0");
    for (int index : {8, 10, 11, 14})
    {
        auto bad = rom;
        bad[index] = index == 8 ? 0x10 : 1;
        check(!Cartridge(bad).isValid(), "unsupported NES 2.0 header");
    }
    for (int flag : {2, 4, 8})
    {
        auto bad = rom;
        bad[6] |= flag;
        check(!Cartridge(bad).isValid(), "unsupported board flags");
    }
    check(!Cartridge(image(8, 4)).isValid() && !Cartridge(image(4, 8)).isValid() &&
              !Cartridge(image(4, 0)).isValid(),
          "capacity");

    Bytes unif(32);
    std::copy_n("UNIF", 4, unif.begin());
    auto chunk = [&](const char *id, const Bytes &data)
    {
        unif.insert(unif.end(), id, id + 4);
        for (unsigned shift = 0; shift < 32; shift += 8)
            unif.push_back(uint8_t(data.size() >> shift));
        unif.insert(unif.end(), data.begin(), data.end());
    };
    const std::string board = "UNL-22211";
    chunk("MAPR", Bytes(board.c_str(), board.c_str() + board.size() + 1));
    chunk("MIRR", {0});
    chunk("PRG0", Bytes(16384, 0xAB));
    chunk("CHR0", Bytes(8192, 0xCD));
    Cartridge cart(unif);
    check(cart.isValid() && cart.getMapperId() == 132 && cart.getMirrorMode() == MirrorMode::HORIZONTAL, "UNIF");
}

int main()
{
    banks();
    registers();
    formats();
}