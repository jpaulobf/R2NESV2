#include "Core/Cartridge/Mappers/Mapper015.h"
#include "TestFixtures.h"
#include "MapperMulticartSmoke.h"
#include <algorithm>
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;
static void check(bool ok, const char *message)
{
    if (!ok)
        throw std::runtime_error(message);
}

static std::vector<uint8_t> makeRom(unsigned prg = 32, unsigned chr = 0, bool nes2 = false)
{
    std::vector<uint8_t> rom(16 + prg * 0x4000 + chr * 0x2000, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = uint8_t(prg);
    rom[5] = uint8_t(chr);
    rom[6] = 0xF0;
    rom[7] = nes2 ? 8 : 0;
    if (nes2 && !chr)
        rom[11] = 7;
    for (unsigned page = 0; page < prg * 2; ++page)
        std::fill_n(rom.begin() + 16 + page * 0x2000, 0x2000, uint8_t(page));
    return rom;
}

static void banking()
{
    for (unsigned prg : {1, 2, 4, 8, 16, 32, 64})
        for (bool nes2 : {false, true})
        {
            FixtureCartridge cart(makeRom(prg, 0, nes2));
            check(cart.isValid() && cart.getMapperId() == 15, "Mapper 15 rejected");
            uint8_t data = 0;
            check(!cart.cpuRead(0x6000, data) && !cart.cpuWrite(0x7FFF, 1, 0), "Unexpected PRG RAM");
            check(cart.getMirrorMode() == MirrorMode::VERTICAL, "Power-on mirroring");
            for (unsigned value = 0; value < 256; ++value)
            {
                const unsigned page = (value & 63) * 2;
                const unsigned half = page + (value >> 7);
                const unsigned pages[4][4] = {
                    {page & ~2u, (page & ~2u) + 1, page | 2, page | 3},
                    {page, page + 1, page | 14, page | 15},
                    {half, half, half, half},
                    {page, page + 1, page, page + 1}};
                for (unsigned mode = 0; mode < 4; ++mode)
                {
                    check(cart.cpuWrite(0xFFFC + mode, uint8_t(value), 0), "Latch write failed");
                    check(cart.getMirrorMode() == (value & 64 ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL),
                          "Mirroring mismatch");
                    for (unsigned window = 0; window < 4; ++window)
                        for (unsigned offset : {0, 0x1FFF})
                        {
                            const uint16_t addr = 0x8000 + window * 0x2000 + offset;
                            check(cart.cpuRead(addr, data) && data == pages[mode][window] % (prg * 2),
                                  "PRG mapping mismatch");
                        }
                }
            }
        }
}

static void console()
{
    FixtureNES nes("");
    auto cart = std::make_shared<FixtureCartridge>(makeRom(64, 0, true));
    check(cart->isValid() && nes.insertCartridge(cart), "Console fixture failed");
    auto &bus = nes.getBus();
    auto &ppu = nes.getPpu();
    for (uint16_t addr : {0, 0x1FFF})
    {
        bus.cpuWrite(0x8001, 0);
        ppu.ppuWrite(addr, 0xA5);
        bus.cpuWrite(0x8000, 0);
        ppu.ppuWrite(addr, 0);
        check(ppu.ppuRead(addr) == 0xA5, "Mode 0 CHR protection");
        bus.cpuWrite(0x8002, 0);
        ppu.ppuWrite(addr, 0x5A);
        bus.cpuWrite(0x8003, 0);
        ppu.ppuWrite(addr, 0);
        check(ppu.ppuRead(addr) == 0x5A, "Mode 3 CHR protection");
    }
    bus.cpuWrite(0x8002, 0xFF);
    std::stringstream saved;
    check(nes.saveState(saved), "Save failed");
    ppu.ppuWrite(0, 0);
    bus.cpuWrite(0x8000, 0);
    check(nes.loadState(saved) && bus.cpuRead(0x8000) == 127 && ppu.ppuRead(0) == 0x5A &&
              cart->getMirrorMode() == MirrorMode::HORIZONTAL,
          "Console state restore failed");

    for (const auto &invalid : {std::string(), std::string(1, 0), std::string(2, 4)})
    {
        std::stringstream input(invalid);
        cart->getMapper()->loadState(input);
        check(input.fail() && bus.cpuRead(0x8000) == 127 && cart->getMirrorMode() == MirrorMode::HORIZONTAL,
              "Invalid mapper state applied");
    }
    nes.reset();
    check(bus.cpuRead(0x8000) == 0 && bus.cpuRead(0xE000) == 3 && cart->getMirrorMode() == MirrorMode::VERTICAL,
          "Reset mapper state mismatch");
}

static void legacyHacks()
{
    auto rom = makeRom();
    rom[6] |= 4;
    rom.insert(rom.begin() + 16, 512, 0xA5);
    FixtureCartridge trained(rom);
    uint8_t data = 0;
    check(trained.isValid() && trained.cpuRead(0x7000, data) && data == 0xA5 &&
              trained.cpuRead(0x71FF, data) && data == 0xA5 && trained.cpuRead(0x7200, data) && !data &&
              trained.cpuRead(0x8000, data) && !data,
          "Trainer placement");
    check(trained.getMapper()->getBatteryData().empty(), "Volatile RAM persisted");
    rom.resize(511);
    check(!FixtureCartridge(rom).isValid(), "Truncated trainer accepted");

    rom = makeRom();
    rom[6] |= 2;
    FixtureCartridge cart(rom);
    check(cart.isValid(), "Battery hack rejected");
    auto mapper = cart.getMapper();
    for (uint16_t addr : {0x6000, 0x7FFF})
        check(cart.cpuWrite(addr, 0x34, 0) && cart.cpuRead(addr, data) && data == 0x34, "PRG RAM");
    for (uint16_t addr : {0x8000, 0x8003})
        check(cart.cpuWrite(addr, 1, 0) && cart.ppuWrite(0, uint8_t(addr + 1), 0) &&
                  cart.ppuRead(0, data, 0) && data == uint8_t(addr + 1),
              "Hack CHR writes");
    auto battery = mapper->getBatteryData();
    check(battery.size() == 8192 && battery.front() == 0x34 && battery.back() == 0x34, "Battery export");
    std::stringstream state;
    mapper->saveState(state);
    battery.front() = 0x99;
    check(mapper->setBatteryData(battery) && !mapper->setBatteryData({1}), "Battery import");
    mapper->reset();
    check(cart.cpuRead(0x6000, data) && data == 0x99, "Reset cleared RAM");
    std::stringstream truncated(state.str().substr(0, 8193));
    mapper->loadState(truncated);
    check(truncated.fail() && mapper->getBatteryData() == battery, "Partial RAM state applied");
    mapper->loadState(state);
    check(state && cart.cpuRead(0x6000, data) && data == 0x34, "RAM restore");

    Mapper015 ps(64, 0, MirrorMode::VERTICAL, Mapper015::Board::PhantasyStar2);
    uint32_t mapped = 0;
    ps.cpuMapWrite(0x8000, mapped, 0x1E, 0);
    for (uint16_t addr : {0x80FB, 0x80F9})
    {
        ps.cpuMapWrite(addr, mapped, (addr >> 1) & 1, 0);
        check(ps.cpuMapRead(0x955B, mapped, data) && mapped == 0x7955B &&
                  ps.getMirrorMode() == (addr == 0x80FB ? MirrorMode::HORIZONTAL : MirrorMode::VERTICAL),
              "Phantasy Star 2 changed code bank");
    }
    check(cart.cpuWrite(0x80FB, 1, 0) && cart.cpuRead(0x8000, data) && data == 2,
          "Phantasy Star 2 quirk leaked to other boards");
}

static void invalidImages()
{
    for (bool nes2 : {false, true})
    {
        for (unsigned prg : {0, 3, 128})
            check(!FixtureCartridge(makeRom(prg, 0, nes2)).isValid(), "Invalid PRG accepted");
        check(!FixtureCartridge(makeRom(32, 1, nes2)).isValid(), "CHR ROM accepted");
        for (uint8_t flag : {2, 4, 8})
        {
            if (!nes2 && flag != 8)
                continue;
            auto r = makeRom(32, 0, nes2);
            r[6] |= flag;
            check(!FixtureCartridge(r).isValid(), "Unsupported flag accepted");
        }
        auto r = makeRom(32, 0, nes2);
        r.pop_back();
        check(!FixtureCartridge(r).isValid(), "Truncated PRG accepted");
    }
    for (int field : {8, 10, 11, 14})
    {
        auto r = makeRom(32, 0, true);
        r[field] = field == 8 ? 0x10 : 1;
        check(!FixtureCartridge(r).isValid(), "Unsupported NES 2.0 configuration accepted");
    }
}

static void bioHazardNmi(const char *path)
{
    FixtureNES nes("");
    check(nes.insertCartridge(path), "Bio Hazard load failed");
    auto &bus = nes.getBus();
    auto &cpu = nes.getCpu();
    check(bus.cart->getMapperId() == 15 && bus.cart->getRomHash() == "BABE5C1C", "Unexpected Bio Hazard dump");
    // O jogo volta do banco 1 para o 0. A NMI ocorre após o JMP, antes de STA $0345.
    for (int i = 0; i < 7; ++i)
        cpu.clock();
    bus.cpuWrite(0x8000, 0x42);
    bus.cpuWrite(0x0345, 1);
    bus.cpuWrite(0x0346, 0xFF);
    bus.cpuWrite(0x006C, 0x88);
    cpu.pc = 0x8000;
    bool injected = false, handler = false;
    for (int cycle = 0; cycle < 20000; ++cycle)
    {
        if (cpu.complete() && cpu.pc == 0x800E && !injected)
        {
            cpu.nmi();
            injected = true;
        }
        if (cpu.complete() && cpu.pc == 0xFD53)
            handler = true;
        if (handler && cpu.complete() && cpu.pc == 0x8035 && cpu.stkp == 0xFD)
        {
            check(bus.cpuRead(0x0345) == 0 && bus.cpuRead(0xFF47) == 0x68, "Wrong return bank");
            return;
        }
        cpu.clock();
    }
    std::cerr << "PC at timeout: $" << std::hex << cpu.pc << std::dec << "\n";
    throw std::runtime_error("Bio Hazard NMI failed to return");
}

int main(int argc, char **argv)
{
    try
    {
        banking();
        legacyHacks();

        console();
        invalidImages();
        if (argc == 3 && std::string(argv[1]) == "--bio-hazard")
            bioHazardNmi(argv[2]);
        else if (argc > 2)
            throw std::runtime_error("Pass at most one optional ROM");
        if (argc == 2)
            smokeMulticart(argv[1], 15);
        std::cout << "Mapper 15 tests passed\n";
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}