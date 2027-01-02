#include "TestFixtures.h"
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
    Bytes rom(16);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[6] = 0x13; // iNES legado com bateria, como a tradução de DBZ III.
    rom[7] = 0x10;
    for (unsigned i = 0; i < prg * 2; ++i)
        rom.insert(rom.end(), 8192, i);
    for (unsigned i = 0; i < chr * 8; ++i)
        rom.insert(rom.end(), 1024, i);
    return rom;
}

static uint8_t read(Cartridge &c, uint16_t addr)
{
    uint8_t d = 0;
    check(c.cpuRead(addr, d), "CPU read");
    return d;
}

static void write(Cartridge &c, uint16_t addr, uint8_t data)
{
    check(c.cpuWrite(addr, data, 0), "CPU write");
}

static uint8_t tile(Cartridge &c, uint16_t addr)
{
    uint8_t d = 0;
    check(c.ppuRead(addr, d, 0), "PPU read");
    return d;
}

static std::string snapshot(Cartridge &c)
{
    std::ostringstream s;
    c.getMapper()->saveState(s);
    return s.str();
}

static void banks()
{
    Cartridge c(image());
    check(c.isValid() && c.getMapperId() == 17 && c.getMapper()->getBatteryData().empty(), "iNES");
    check(c.getMirrorMode() == MirrorMode::VERTICAL && read(c, 0xFFFC) == 31, "Reset vector");
    check(read(c, 0x5500) == 0x47 && read(c, 0x5507) == 31, "Initial register cache");
    for (unsigned slot = 0; slot < 4; ++slot)
    {
        const unsigned base = 0x8000 + slot * 8192;
        check(read(c, base) == 28 + slot, "Initial PRG");
        write(c, 0x4504 + slot, 0xE0 + slot);
        check(read(c, base) == slot && read(c, base + 8191) == slot, "4M PRG");
    }
    for (unsigned i = 0; i < 8; ++i)
        write(c, 0x4510 + i, 255 - i);
    for (unsigned i = 0; i < 8; ++i)
        check(tile(c, i * 1024) == 255 - i && tile(c, i * 1024 + 1023) == 255 - i, "1K CHR");
    for (unsigned i = 0; i < 4; ++i)
    {
        write(c, 0x4500, 0x47 | (i << 4));
        write(c, 0x7FFF, 22 + i);
    }
    for (unsigned i = 0; i < 4; ++i)
    {
        write(c, 0x4500, 0x47 | (i << 4));
        check(read(c, 0x7FFF) == 22 + i, "WRAM banks");
    }
    write(c, 0x42FE, 0x20);
    check(c.getMirrorMode() == MirrorMode::ONESCREEN_LO, "Single low");
    write(c, 0x42FE, 0x30);
    check(c.getMirrorMode() == MirrorMode::ONESCREEN_HI, "Single high");
    write(c, 0x42FF, 0x30);
    check(c.getMirrorMode() == MirrorMode::HORIZONTAL, "Horizontal");
    write(c, 0x42FF, 0x80);
    check(!c.ppuWrite(0, 77, 0), "CHR write protection");
    write(c, 0x42FD, 0x20);
    write(c, 0x8000, 99);
    check(c.ppuWrite(0, 77, 0) && tile(c, 0) == 77 && read(c, 0x8000) == 99, "Writable memory");
    const auto saved = snapshot(c);
    c.getMapper()->reset();
    check(read(c, 0x8000) == 28 && tile(c, 0) == 0 && read(c, 0x7FFF) == 0, "Hard reset");
    std::istringstream restore(saved);
    c.getMapper()->loadState(restore);
    check(restore && snapshot(c) == saved && tile(c, 0) == 77 && read(c, 0x8000) == 99, "Restore");
    for (int field : {2, 4, 7, 9, 10, 11, -1})
    {
        auto bytes = saved;
        if (field == -1)
            bytes.pop_back();
        else
            bytes[field] = char(255);
        std::istringstream bad(bytes);
        c.getMapper()->loadState(bad);
        check(bad.fail() && snapshot(c) == saved, "Atomic state rejection");
    }
}

static void modes()
{
    Cartridge c(image(32, 32));
    write(c, 0x43FE, 0);
    write(c, 0xA000, 0xFE);
    check(read(c, 0xA000) == 63, "2M PRG");
    write(c, 0x4500, 0x46);
    check(tile(c, 0) == 16, "8K CHR");
    write(c, 0x43FF, 0);
    write(c, 0x42FF, 0);
    write(c, 0x8000, 5);
    check(read(c, 0x8000) == 10 && read(c, 0xFFFF) == 15, "Latch PRG");
    write(c, 0x4500, 0x45);
    write(c, 0x451B, 100);
    check(tile(c, 0x2FFF) == 100, "CHR nametable");
    write(c, 0x4500, 0x43);
    write(c, 0x4510, 8);
    write(c, 0x4512, 20);
    check(tile(c, 0) == 8, "MMC4 initial");
    c.ppuReadOccurred(0x0FE8);
    check(tile(c, 0) == 20, "MMC4 FE");
    c.ppuReadOccurred(0x0FD8);
    check(tile(c, 0) == 8, "MMC4 FD");
}

static void irq()
{
    Cartridge c(image());
    write(c, 0x4502, 0xFE);
    write(c, 0x4503, 0xFF);
    c.tick();
    check(!c.getIrqFlag(), "Early M2 IRQ");
    c.tick();
    check(c.getIrqFlag(), "Missing M2 IRQ");
    write(c, 0x4502, 0xFE);
    check(!c.getIrqFlag(), "IRQ acknowledge");
    write(c, 0x4500, 0x4F);
    write(c, 0x4503, 0xFF);
    c.ppuAddressUpdated(0x1000, 0);
    const auto saved = snapshot(c);
    c.getMapper()->reset();
    std::istringstream restore(saved);
    c.getMapper()->loadState(restore);
    c.tick();
    c.ppuAddressUpdated(0x1FFF, 1);
    check(!c.getIrqFlag(), "Repeated high A12 or wrong clock source");
    c.ppuAddressUpdated(0, 2);
    c.ppuAddressUpdated(0x1000, 3);
    check(c.getIrqFlag(), "A12 IRQ after restore");
    write(c, 0x4501, 0);
    check(!c.getIrqFlag(), "IRQ disable");
}

static void trainers()
{
    for (unsigned sub = 0; sub <= 3; ++sub)
    {
        auto rom = image(4, 0);
        rom[6] = 0x14;
        rom[7] = 0x18;
        rom[8] = sub << 4;
        rom[11] = 7;
        rom.insert(rom.begin() + 16, 512, 0xEA);
        const uint8_t code[] = {0xA9, 0x5A, 0x85, 0x30, 0x4C, 0x00, 0x80};
        std::copy_n(code, sizeof(code), rom.begin() + 16);
        auto cart = std::make_shared<Cartridge>(rom);
        auto nes = std::make_unique<NES>();
        check(nes->insertCartridge(cart), "Trainer load");
        const unsigned addr = sub ? 0x5C00 + sub * 256 : 0x7000;
        for (int pass = 0; pass < 2; ++pass)
        {
            nes->reset();
            uint8_t d = 0;
            check(cart->cpuRead(0xFFFD, d, true) && d == 7, "Peek consumed trainer");
            check(read(*cart, addr) == 0xA9 && read(*cart, addr + 511) == 0xEA, "Trainer placement");
            for (int i = 0; i < 7; ++i)
                nes->stepNTSC();
            check(nes->getCpu().pc == addr && read(*cart, 0xFFFD) == 7, "Trainer reset vector");
            for (int i = 0; i < 6; ++i)
                nes->stepNTSC();
            check(nes->getBus().cpuRead(0x30) == 0x5A, "Trainer execution");
            write(*cart, addr, 0);
        }
    }
}

static void headers()
{
    auto rom = image();
    rom.pop_back();
    check(!Cartridge(rom).isValid(), "Truncated CHR");
    rom.resize(100);
    check(!Cartridge(rom).isValid(), "Truncated PRG");
    for (const auto &bad : {image(64, 1), image(4, 64), image(3, 1)})
        check(!Cartridge(bad).isValid(), "Invalid capacity");
    rom = image(2, 1);
    rom[6] = 0x10;
    rom[7] = 0x18;
    rom[8] = 0x40;
    check(!Cartridge(rom).isValid(), "Unknown submapper");
}

static void boot(const char *path)
{
    auto cart = std::make_shared<FixtureCartridge>(path);
    auto nes = std::make_unique<NES>();
    check(cart->getMapperId() == 17 && nes->insertCartridge(cart), "Super Magic Card load");
    nes->reset();
    auto advance = [&](unsigned count)
    {
        while (count--)
        {
            while (!nes->isFrameComplete())
                nes->step();
            nes->clearFrameComplete();
        }
    };
    // A abertura de DBZ III passa por uma tela branca uniforme perto do frame 600.
    bool visible = false;
    for (int i = 0; i < 12; ++i)
    {
        advance(60);
        const auto *pixels = nes->getPpu().getFrameBuffer();
        visible |= std::any_of(pixels, pixels + 256 * 240, [&](auto p)
                               { return p != pixels[0]; });
    }
    check(visible, "Blank video");
    std::stringstream snapshot;
    check(nes->saveState(snapshot), "Snapshot");
    advance(60);
    std::ostringstream expected, replay;
    check(nes->saveState(expected) && nes->loadState(snapshot), "Restore");
    advance(60);
    check(nes->saveState(replay) && replay.str() == expected.str(), "Replay mismatch");
    std::cout << "Mapper 17 " << cart->getRomHash() << " video and replay OK\n";
}

int main(int argc, char **argv)
try
{
    banks();
    modes();
    irq();
    trainers();
    headers();
    for (int i = 1; i < argc; ++i)
        boot(argv[i]);
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}