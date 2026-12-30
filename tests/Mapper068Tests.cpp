#include "Core/NES.h"
#include <algorithm>
#include <memory>
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;
using Bytes = std::vector<uint8_t>;

static void check(bool result, const char *why)
{
    if (!result)
        throw std::runtime_error(why);
}

static Bytes image(unsigned prg = 16, unsigned chr = 32)
{
    Bytes rom(16 + prg * 0x4000 + chr * 0x2000);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[6] = 0x42; // iNES com bateria
    rom[7] = 0x40;
    auto payload = rom.begin() + 16;
    for (unsigned bank = 0; bank < prg; ++bank)
        std::fill_n(payload + bank * 0x4000, 0x4000, bank);
    payload += prg * 0x4000;
    for (unsigned bank = 0; bank < chr * 8; ++bank)
        for (unsigned offset = 0; offset < 1024; ++offset)
            payload[bank * 1024 + offset] = uint8_t(bank ^ offset);
    return rom;
}

static void banksAndStates()
{
    auto nes = std::make_unique<NES>();
    auto cart = std::make_shared<Cartridge>(image());
    check(nes->insertCartridge(cart) && cart->getMapperId() == 68, "Sunsoft-4 rejected");
    nes->reset();
    auto &bus = nes->getBus();
    auto &ppu = nes->getPpu();
    auto mapper = cart->getMapper();

    check(bus.cpuRead(0x8000) == 0 && bus.cpuRead(0xffff) == 15, "Initial PRG");
    for (unsigned bank = 0; bank < 16; ++bank)
    {
        bus.cpuWrite(0xffff, 0xe0 | bank);
        check(bus.cpuRead(0x8000) == bank && bus.cpuRead(0xbfff) == bank &&
                  bus.cpuRead(0xc000) == 15 && bus.cpuRead(0xffff) == 15,
              "16 KiB PRG bank");
    }
    bus.cpuWrite(0x6000, 0x51);
    bus.cpuDataBus = 0xa2;
    check(bus.cpuRead(0x6000) == 0xa2, "Disabled RAM drove the bus");
    bus.cpuWrite(0xf000, 0x15);
    check(bus.cpuRead(0x6000) == 0, "Disabled RAM changed");
    bus.cpuWrite(0x6000, 0x35);
    bus.cpuWrite(0x7fff, 0x81);
    const auto battery = mapper->getBatteryData();
    check(battery.size() == 8192 && battery.front() == 0x35 && battery.back() == 0x81, "Battery");
    check(!mapper->setBatteryData(Bytes(8191)) && mapper->getBatteryData() == battery, "Short battery");

    const uint8_t banks[] = {7, 0x3f, 0x40, 0x7f};
    for (int i = 0; i < 4; ++i)
        bus.cpuWrite(0x8abc + 0x1000 * i, banks[i] | 0x80);
    for (int i = 0; i < 4; ++i)
    {
        const int base = i * 0x800;
        ppu.ppuWrite(base, 0);
        uint8_t peek = 0;
        check(ppu.ppuRead(base) == 2 * banks[i] &&
                  ppu.ppuRead(base + 0x7ff) == ((2 * banks[i] + 1) ^ 255) &&
                  bus.ppuPeek(base + 0x400, peek, PpuReadContext::Sprite) && peek == 2 * banks[i] + 1,
              "CHR pattern bank, ROM protection or sprite peek");
    }

    bus.cpuWrite(0xcfff, 0x03);
    bus.cpuWrite(0xd123, 0xc5);
    bus.cpuWrite(0xe000, 0);
    ppu.ppuWrite(0x2000, 0x11);
    ppu.ppuWrite(0x2400, 0x22);
    const int pages[4][4] = {{0, 1, 0, 1}, {0, 0, 1, 1}, {0, 0, 0, 0}, {1, 1, 1, 1}};
    for (int mode = 0; mode < 4; ++mode)
    {
        for (int table = 0; table < 4; ++table)
        {
            const unsigned base = 0x2000 + 0x400 * table;
            const unsigned page = pages[mode][table];
            const unsigned bank = page ? 0xc5 : 0x83;
            bus.cpuWrite(0xefff, 0xfc | mode);
            uint8_t peek = 0;
            check(ppu.ppuRead(base) == bank && ppu.ppuRead(base + 0x3ff) == (bank ^ 255) &&
                      bus.ppuPeek(base + 0x3c0, peek) && peek == (bank ^ 0xc0),
                  "CHR nametable or attribute");
            ppu.ppuWrite(base, 0x77);
            ppu.ppuWrite(base + 0x1000, 0x88);
            check(ppu.ppuRead(base + 0x1000) == bank, "Nametable ROM mirror or write protection");
            bus.cpuWrite(0xe000, mode);
            check(ppu.ppuRead(base) == (page ? 0x22 : 0x11), "Hidden CIRAM changed or wrong mirroring");
        }
    }

    bus.cpuWrite(0xe000, 0x13);
    ppu.ppuWrite(0x3f00, 0x16);
    check(ppu.ppuRead(0x3f00) == 0x16, "Mapper intercepted palette");
    std::stringstream state;
    check(nes->saveState(state), "Saving NES");
    bus.cpuWrite(0x6000, 0);
    mapper->reset();
    check(bus.cpuRead(0x8000) == 0 && ppu.ppuRead(0x2000) == 0x11 &&
              mapper->getBatteryData().back() == 0x81,
          "Reset");
    check(nes->loadState(state) && bus.cpuRead(0x6000) == 0x35 && bus.cpuRead(0x8000) == 5 &&
              ppu.ppuRead(0x2000) == 0xc5 && ppu.ppuRead(0x1800) == 0xfe,
          "State restore");
    std::ostringstream raw;
    mapper->saveState(raw);
    check(mapper->setBatteryData(Bytes(8192, 0xaa)), "Battery import");
    for (int index : {0, 5, 11, 12, -1})
    {
        auto bytes = raw.str();
        if (index < 0)
            bytes.pop_back();
        else
            bytes[index] = char(0xff);
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        check(!bad && bus.cpuRead(0x6000) == 0xaa && ppu.ppuRead(0x2000) == 0xc5, "Invalid state committed");
    }
}

static void headers()
{
    auto rom = image(8, 16);
    rom[6] = 0x40;
    rom[7] = 0x48; // NES 2.0 sem RAM
    Cartridge small(rom);
    check(small.isValid(), "NES 2.0");
    uint8_t v = 0;
    small.cpuWrite(0xf111, 0x1f, 0);
    check(!small.cpuRead(0x6000, v) && small.cpuRead(0x8000, v) && v == 7, "Absent RAM or PRG wrapping");
    small.cpuWrite(0x8000, 0xff, 0);
    small.cpuWrite(0xc000, 0x82, 0);
    small.cpuWrite(0xe000, 0x10, 0);
    check(small.ppuRead(0, v, 0) && v == 126 && small.ppuRead(0x2000, v, 0) && v == 2, "CHR wrapping");
    rom[8] = 0x10;
    rom[10] = 7;
    Cartridge dual(rom);
    check(dual.isValid() && dual.getMapper()->getBatteryData().empty(), "DCS with volatile RAM");
    dual.cpuWrite(0xf000, 0x12, 0);
    check(!dual.cpuRead(0x8000, v) && dual.cpuRead(0xc000, v) && v == 7, "Empty DCS slot");
    dual.cpuWrite(0x6000, 0xab, 0);
    dual.cpuWrite(0xf000, 0x1a, 0);
    check(dual.cpuRead(0x8000, v) && v == 2 && dual.cpuRead(0x6000, v) && v == 0xab, "Internal DCS slot");

    for (auto [index, value] : {std::pair{6, 0x44}, {6, 0x48}, {8, 0x20}, {10, 8}, {10, 0x77}, {11, 7}, {14, 1}})
    {
        auto invalid = rom;
        invalid[index] = value;
        check(!Cartridge(invalid).isValid(), "Unsupported NES 2.0 board accepted");
    }
    rom[6] |= 2;
    rom[10] = 0x70;
    Cartridge persistent(rom);
    check(persistent.isValid() && persistent.getMapper()->getBatteryData().size() == 8192, "NES 2.0 battery");
    check(!Cartridge(image(3, 32)).isValid() && !Cartridge(image(8, 0)).isValid() &&
              !Cartridge(image(8, 64)).isValid(),
          "Invalid ROM sizes");
    auto truncated = image();
    truncated.pop_back();
    check(!Cartridge(truncated).isValid(), "Truncated CHR");
    truncated.resize(16 + 0x4000);
    check(!Cartridge(truncated).isValid(), "Truncated PRG");
}

int main()
try
{
    banksAndStates();
    headers();
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}