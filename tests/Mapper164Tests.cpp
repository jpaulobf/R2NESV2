#include "TestFixtures.h"
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;

static void check(bool ok, const char *why)
{
    if (!ok)
        throw std::runtime_error(why);
}

static std::vector<uint8_t> image(unsigned banks = 32, bool nes2 = false)
{
    std::vector<uint8_t> rom{78, 69, 83, 26, uint8_t(banks), 0, 0x40, 0xA0};
    rom.resize(16);
    if (nes2)
    {
        rom[6] |= 2;
        rom[7] |= 8;
        rom[10] = 0x35; // 512 bytes de EEPROM e 2 KiB de RAM.
        rom[11] = 7;
    }
    for (unsigned bank = 0; bank < banks; ++bank)
        rom.insert(rom.end(), 16384, uint8_t(bank));
    return rom;
}

static void banking()
{
    for (unsigned count : {32, 64, 128})
    {
        FixtureCartridge cart(image(count, true));
        check(cart.isValid() && cart.getMapperId() == 164, "Mapper rejected");
        uint8_t data = 0;
        check(cart.cpuRead(0xFFFC, data) && data == 31, "Reset vector bank");
        for (unsigned high = 0; high < 4; ++high)
            for (unsigned low = 0; low < 256; ++low)
            {
                check(cart.cpuWrite(0x51FF, high | 0xFC, 0) && cart.cpuWrite(0x507E, low, 0), "Register write");
                const unsigned page = low & 15;
                const unsigned first = low & 16 ? page * 2 : page + (low & 32 ? 16 : 0);
                const unsigned last = low & 16 ? first + 1 : low & 64 ? (low & 1 ? 30 : 28)
                                                                      : 31;
                for (uint16_t addr : {0x8000, 0xBFFF, 0xC000, 0xFFFF})
                    check(cart.cpuRead(addr, data) && data == (high * 32 + (addr < 0xC000 ? first : last)) % count,
                          "PRG mapping");
                for (uint8_t mirror : {0x7F, 0x80})
                {
                    cart.cpuWrite(0x53FF, mirror, 0);
                    check(cart.getMirrorMode() == ((low & 16) && mirror == 0x7F ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL), "Mirroring");
                }
            }
        check(!cart.cpuWrite(0x8000, 0, 0) && !cart.cpuWrite(0x5400, 0, 0), "Unexpected write");
    }
}

static void video()
{
    FixtureCartridge cart(image());
    uint8_t data = 0;
    for (unsigned i = 0; i < 4; ++i)
        cart.ppuWrite(0x237 | ((i & 1) << 3) | ((i & 2) << 11), 0x50 + i, 0);
    cart.cpuWrite(0x5000, 0x80, 0);
    for (unsigned i = 0; i < 4; ++i)
    {
        cart.ppuAddressUpdated(0x1000, 0);
        cart.ppuAddressUpdated(0x2000 | (i & 1) | ((i & 2) << 8), 0);
        cart.ppuAddressUpdated(0x23FF, 0);
        for (uint16_t addr : {0x237, 0x23F, 0x1237, 0x123F})
            check(cart.ppuPeek(addr, data, 0) && data == 0x50 + i, "Latched 1 bpp tile");
        cart.ppuWrite(0x237, 0x60 + i, 0);
    }
    cart.getMapper()->reset();
    for (unsigned i = 0; i < 4; ++i)
        check(cart.ppuRead(0x237 | ((i & 1) << 3) | ((i & 2) << 11), data, 0) &&
                  data == 0x60 + i,
              "1 bpp writes or reset");
}

static void memory()
{
    FixtureNES nes("");
    auto cart = std::make_shared<FixtureCartridge>(image());
    check(nes.insertCartridge(cart), "Console insert");
    auto &bus = nes.getBus();
    auto mapper = cart->getMapper();
    bus.cpuWrite(0x67FF, 0xCA);
    check(bus.cpuRead(0x7FFF) == 0xCA, "2K RAM mirror");
    auto send = [&](unsigned word, unsigned count)
    {
        while (count)
        {
            const unsigned pins = 0x10 | ((word >> --count) & 1);
            bus.cpuWrite(0x52FF, pins);
            bus.cpuWrite(0x5200, pins | 4);
        }
    };
    auto start = [&](unsigned command)
    {
        bus.cpuWrite(0x5200, 0);
        send(command, 12);
    };
    auto receive = [&]()
    {
        unsigned result = 0;
        for (int i = 0; i < 8; ++i)
        {
            send(0, 1);
            result = result * 2 + !(bus.cpuRead(0x55FF) & 4);
        }
        return result;
    };
    start(0xA00);
    send(0, 8);
    check(mapper->getBatteryData() == std::vector<uint8_t>(512, 255), "Power-on write protection");
    start(0x980); // EWEN
    start(0x880); // WRAL
    send(0xC3, 8);
    start(0xBFF);
    send(0xA, 4);
    bus.cpuWrite(0x5000, 0x15);
    std::stringstream snapshot;
    check(nes.saveState(snapshot), "Snapshot");
    nes.reset();
    bus.cpuWrite(0x67FF, 0);
    check(nes.loadState(snapshot) && bus.cpuRead(0x8000) == 10 && bus.cpuRead(0x67FF) == 0xCA, "Restore");
    send(5, 4);
    start(0xDFF);
    check((bus.cpuRead(0x5500) & 4) && receive() == 0xA5 && receive() == 0xC3, "Sequential read wrap");
    start(0xDFF);
    send(0, 3);
    std::stringstream reading;
    check(nes.saveState(reading), "Mid-read snapshot");
    const unsigned tail = receive();
    check(tail == 0x2E, "Last five bits of A5 and first three of C3");
    check(nes.loadState(reading) && receive() == tail, "Mid-read resume");
    auto battery = mapper->getBatteryData();
    start(0xFFF);
    check(mapper->getBatteryData().back() == 255, "Erase byte");
    start(0x900);
    check(mapper->getBatteryData() == std::vector<uint8_t>(512, 255), "Erase all");
    check(mapper->setBatteryData(battery) && !mapper->setBatteryData({0}), "Battery import");
    start(0x800); // EWDS
    start(0x900);
    check(mapper->getBatteryData() == battery, "Write disable");
    std::ostringstream saved;
    mapper->saveState(saved);
    // EWDS completo: sem dados e com a linha de saída em repouso.
    for (int index : {1, 3, 5, 6, 9, 10, -1})
    {
        auto bytes = saved.str();
        if (index < 0)
            bytes.pop_back();
        else
            bytes[index] = index == 10 ? 0 : char(255);
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        std::ostringstream after;
        mapper->saveState(after);
        check(bad.fail() && after.str() == saved.str(), "Corrupt mapper state");
    }
}

static void headers()
{
    auto rom = image(32, true);
    for (int field : {6, 8, 10, 11, 14})
    {
        auto bad = rom;
        bad[field] |= field == 8 ? 16 : field == 6 ? 8
                                                   : 128;
        if (field == 14)
            bad[field] = 1;
        check(!FixtureCartridge(bad).isValid(), "Invalid header");
    }
    rom[6] &= ~2;
    rom[10] = 0;
    FixtureCartridge bare(rom);
    uint8_t value = 0;
    check(bare.isValid() && !bare.cpuRead(0x6000, value) && bare.getMapper()->getBatteryData().empty(), "No RAM");
    rom[10] = 7;
    FixtureCartridge full(rom);
    check(full.cpuWrite(0x6000, 42, 0) && full.cpuRead(0x6800, value) && value == 0, "8K RAM");
    rom.pop_back();
    check(!FixtureCartridge(rom).isValid(), "Truncated PRG");
    check(!FixtureCartridge(image(33)).isValid(), "Non-power-of-two PRG");
}

static void boot(const char *path)
{
    auto cart = std::make_shared<FixtureCartridge>(path);
    auto nes = std::make_unique<NES>();
    check(cart->isValid() && cart->getMapperId() == 164 && nes->insertCartridge(cart), "Mapper 164 ROM");
    nes->reset();
    auto advance = [&](unsigned frames)
    {
        while (frames--)
        {
            while (!nes->isFrameComplete())
                nes->step();
            nes->clearFrameComplete();
        }
    };
    advance(180);
    std::stringstream snapshot;
    check(nes->saveState(snapshot), "Game snapshot");
    advance(60);
    const auto *pixels = nes->getPpu().getFrameBuffer();
    check(std::any_of(pixels, pixels + 256 * 240, [&](auto p)
                      { return p != pixels[0]; }),
          "Blank video");
    std::ostringstream expected, replay;
    check(nes->saveState(expected) && nes->loadState(snapshot), "Game restore");
    advance(60);
    check(nes->saveState(replay) && replay.str() == expected.str(), "Game replay mismatch");
    std::cout << path << " (" << cart->getRomHash() << ") replay OK\n";
}

int main(int argc, char **argv)
{
    banking();
    video();
    memory();
    headers();
    for (int i = 1; i < argc; ++i)
        boot(argv[i]);
}