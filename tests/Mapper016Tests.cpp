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

static Bytes image(int variant = 0, unsigned size = 0)
{
    Bytes rom(16 + 8 * 16384 + 16 * 8192);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = 8;
    rom[5] = 16;
    rom[6] = size ? 2 : 0;
    rom[7] = 0x18;
    rom[8] = variant << 4;
    rom[10] = size / 8;
    auto base = rom.begin() + 16;
    for (unsigned bank = 0; bank < 8; ++bank)
        std::fill_n(base + bank * 16384, 16384, bank);
    base += 8 * 16384;
    for (unsigned bank = 0; bank < 128; ++bank)
        std::fill_n(base + bank * 1024, 1024, bank);
    return rom;
}

static void mapping(unsigned variant, uint16_t base)
{
    auto nes = std::make_unique<NES>();
    auto cart = std::make_shared<Cartridge>(image(variant));
    check(nes->insertCartridge(cart) && cart->getMapperId() == 16, "FCG load");
    nes->reset();
    auto &bus = nes->getBus();
    auto &ppu = nes->getPpu();
    uint8_t v = 0;
    check(!cart->cpuRead(0x6000, v) && cart->getMapper()->getBatteryData().empty(), "Unexpected RAM");
    if (variant)
        check(!cart->cpuWrite(variant == 4 ? 0x8008 : 0x6008, 2, 0), "Wrong register window");
    bus.cpuWrite(base + 8, 0xfd);
    check(bus.cpuRead(0x8000) == 5 && bus.cpuRead(0xbfff) == 5 &&
              bus.cpuRead(0xc000) == 7 && bus.cpuRead(0xffff) == 7,
          "PRG banking");
    for (int i = 0; i < 8; ++i)
        bus.cpuWrite(base + i, 0xf0 + i);
    for (int i = 0; i < 8; ++i)
    {
        ppu.ppuWrite(i * 1024, 1);
        check(ppu.ppuRead(i * 1024) == 0x70 + i && bus.ppuPeek(i * 1024 + 1023, v, PpuReadContext::Sprite) &&
                  v == 0x70 + i,
              "CHR banks or protection");
    }
    ppu.getVram().writeRaw(0, 0x60);
    ppu.getVram().writeRaw(1024, 0x61);
    const int pages[] = {0b1010, 0b1100, 0, 15};
    for (int m = 0; m < 4; ++m)
    {
        bus.cpuWrite(base + 9, 0xfc + m);
        for (int i = 0; i < 4; ++i)
            check(ppu.ppuRead(0x2000 + i * 1024) == 0x60 + ((pages[m] >> i) & 1), "Mirroring");
    }

    bus.cpuWrite(base + 11, 0);
    bus.cpuWrite(base + 12, 1);
    bus.cpuWrite(base + 10, 1);
    cart->tick(); // $0100 -> $00FF
    bus.cpuWrite(base + 11, 2);
    const int remaining = base >= 0x8000 ? 255 : 2;
    std::stringstream save;
    check(nes->saveState(save), "Save failed");
    cart->getMapper()->reset();
    check(nes->loadState(save) && bus.cpuRead(0x8000) == 5 && ppu.ppuRead(0) == 0x70 &&
              ppu.ppuRead(0x2000) == 0x61,
          "Mapper restore");
    for (int i = 0; i < remaining; ++i)
        cart->tick();
    check(!cart->getIrqFlag(), "Early IRQ");
    cart->tick();
    check(cart->getIrqFlag(), "Missing IRQ");
    cart->clearIrqFlag();
    check(cart->getIrqFlag(), "IRQ cleared without control write");
    bus.cpuWrite(base + 10, 0);
    cart->tick();
    check(!cart->getIrqFlag(), "IRQ acknowledge");
    bus.cpuWrite(base + 11, 0);
    bus.cpuWrite(base + 12, 0);
    bus.cpuWrite(base + 10, 1);
    cart->tick();
    check(cart->getIrqFlag(), "Zero IRQ");
}

static void serial(unsigned size)
{
    Cartridge cart(image(size == 128 ? 1 : 5, size));
    check(cart.isValid(), "EEPROM load");
    auto mapper = cart.getMapper();
    auto line = [&](int data)
    { cart.cpuWrite(0xfffd, data, 0); };
    auto sample = [&]
    {
        uint8_t data = 0xa5;
        check(cart.cpuRead(0x7fff, data, true) && (data & 0xef) == 0xa5, "Open bus D4");
        return (data & 0x10) != 0;
    };
    auto start = [&]
    { line(0x40); line(0x60); line(0x20); line(0); };
    auto stop = [&]
    { line(0); line(0x20); line(0x60); };
    auto restore = [&]
    {
        std::stringstream state;
        mapper->saveState(state);
        mapper->reset();
        check(mapper->setBatteryData(Bytes(size, 0)), "Battery setup");
        mapper->loadState(state);
        check(!state.fail(), "Serial restore");
    };
    auto send = [&](uint8_t v, bool ack = true)
    {
        for (unsigned mask = 128; mask; mask >>= 1)
        {
            const int d = v & mask ? 0x40 : 0;
            line(d);
            line(d | 0x20);
            line(d);
        }
        line(0x40);
        line(0x60);
        line(0xe0);
        check(sample() != ack, "Device ACK");
        line(0x40);
    };
    auto read = [&](bool more)
    {
        unsigned v = 0;
        for (int i = 0; i < 8; ++i)
        {
            line(0x60);
            line(0xe0);
            if (i == 3)
                restore();
            v = v * 2 + sample();
            line(0x40);
        }
        const int d = more ? 0 : 0x40;
        line(d);
        line(d | 0x20);
        line(d);
        return v;
    };
    auto seek = [&](unsigned addr)
    {
        start();
        if (size == 128)
            send(addr << 1);
        else
        {
            send(0xa0);
            send(addr);
        }
    };
    check(mapper->getBatteryData() == Bytes(size, 0xff) && !mapper->setBatteryData(Bytes(size + 1)), "Capacity");
    if (size == 256)
    {
        start();
        send(0xa2, false);
        stop();
    }
    seek(size - 1);
    send(0x35);
    restore();
    send(0x91);
    check(mapper->getBatteryData().back() == 0xff, "Write before STOP");
    stop();
    auto battery = mapper->getBatteryData();
    check(battery.back() == 0x35 && battery[size - 4] == 0x91, "Four-byte page wrap");
    battery[0] = 0xd2;
    check(mapper->setBatteryData(battery), "Battery restore");
    mapper->reset();
    if (size == 256)
        seek(size - 1);
    start();
    send(size == 128 ? 0xff : 0xa1);
    check(read(true) == 0x35 && read(false) == 0xd2, "Sequential read wrap or bit order");
    stop();

    std::ostringstream raw;
    mapper->saveState(raw);
    cart.cpuWrite(0x8008, 3, 0);
    for (int fault : {0, 1, 2})
    {
        auto bytes = raw.str();
        if (fault == 0)
            bytes.pop_back();
        else if (fault == 1)
            bytes[5] = 0;
        else
            bytes[bytes.size() - size - 6] = 99;
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        uint8_t v = 0;
        check(!bad && cart.cpuRead(0x8000, v) && v == 3 && mapper->getBatteryData() == battery, "Corrupt state committed");
    }
}

static void headers()
{
    auto rom = image();
    for (auto [index, value] : {std::pair{6, 8}, {6, 4}, {8, 0x20}, {8, 0x30}, {8, 0x60}, {10, 7}, {10, 0x20}, {11, 7}, {14, 1}, {4, 3}, {5, 3}, {5, 0}})
    {
        auto bad = rom;
        bad[index] = value;
        check(!Cartridge(bad).isValid(), "Invalid header accepted");
    }
    check(!Cartridge(image(4, 256)).isValid() && !Cartridge(image(5, 128)).isValid(), "Invalid EEPROM type");
    rom[7] = 0x10;
    rom[6] = 2;
    Cartridge legacy(rom);
    check(legacy.isValid() && legacy.getMapper()->getBatteryData().size() == 256, "Legacy battery");
    rom.pop_back();
    check(!Cartridge(rom).isValid(), "Truncated CHR");
    rom.resize(16384);
    check(!Cartridge(rom).isValid(), "Truncated PRG");
}

int main()
try
{
    mapping(0, 0x6000);
    mapping(0, 0x8000);
    mapping(4, 0x7ff0);
    mapping(5, 0xfff0);
    serial(128);
    serial(256);
    headers();
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}