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

static Bytes image(unsigned prg = 8, unsigned chr = 8)
{
    Bytes rom(16);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[6] = 0x81;
    rom[7] = 0x50;
    for (unsigned i = 0; i < prg * 2; ++i)
        rom.insert(rom.end(), 8192, i);
    for (unsigned i = 0; i < chr * 8; ++i)
        rom.insert(rom.end(), 1024, i);
    return rom;
}

static void banks()
{
    for (unsigned prg : {2, 4, 8})
        for (unsigned chr : {1, 2, 4, 8, 16})
        {
            Cartridge cart(image(prg, chr));
            check(cart.isValid() && cart.getMapperId() == 88 && cart.getMirrorMode() == MirrorMode::VERTICAL, "iNES");
            uint8_t d = 0;
            check(!cart.cpuRead(0x6000, d) && !cart.cpuWrite(0x7FFF, 1, 0) &&
                      !cart.cpuWrite(0xA000, 1, 0) && !cart.cpuWrite(0xFFFF, 1, 0) &&
                      !cart.ppuWrite(0, 1, 0) && !cart.ppuRead(0x2000, d, 0),
                  "Address decode");
            for (unsigned value = 0; value < 256; ++value)
            {
                for (unsigned reg = 0; reg < 8; ++reg)
                {
                    check(cart.cpuWrite(0x9FFE, 0xF8 | reg, 0) && cart.cpuWrite(0x8001, value + reg, 0),
                          "Register mirrors");
                }
                for (unsigned slot = 0; slot < 4; ++slot)
                {
                    const unsigned addr = 0x8000 + slot * 8192;
                    const unsigned expected = slot < 2 ? (value + 6 + slot) % (prg * 2) : prg * 2 - 4 + slot;
                    check(cart.cpuRead(addr, d) && d == expected && cart.cpuRead(addr + 8191, d, true) &&
                              d == expected,
                          "PRG window");
                }
                for (unsigned slot = 0; slot < 8; ++slot)
                {
                    const unsigned addr = slot * 1024;
                    const unsigned page = slot < 4 ? ((value + slot / 2) % 64 / 2) * 2 + slot % 2
                                                   : 64 + (value + slot - 2) % 64;
                    check(cart.ppuRead(addr, d, 0) && d == page % (chr * 8) &&
                              cart.ppuPeek(addr + 1023, d, 0) && d == page % (chr * 8),
                          "CHR A16 or alignment");
                }
            }
            check(!cart.getIrqFlag() && cart.getMirrorMode() == MirrorMode::VERTICAL, "Fixed wiring");
        }
}

static void states()
{
    Cartridge cart(image(8, 16));
    auto mapper = cart.getMapper();
    cart.cpuWrite(0x8000, 6, 0);
    cart.cpuWrite(0x9FFF, 13, 0);
    cart.cpuWrite(0x8000, 3, 0);
    std::stringstream saved;
    mapper->saveState(saved);
    mapper->reset();
    uint8_t d = 0;
    check(cart.cpuRead(0x8000, d) && d == 0, "Reset PRG");
    mapper->loadState(saved);
    check(saved && cart.cpuRead(0x8000, d) && d == 13, "Restore PRG");
    cart.cpuWrite(0x9FFF, 0xFF, 0);
    check(cart.ppuRead(0x1400, d, 0) && d == 127, "Restore pending register select");
    std::ostringstream before;
    mapper->saveState(before);
    for (int i = -1; i < 9; ++i)
    {
        auto bytes = saved.str();
        if (i < 0)
            bytes.pop_back();
        else
            bytes[i] = i == 0 ? 8 : i < 3 ? 1
                                : i < 7   ? 64
                                          : 16;
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        std::ostringstream after;
        mapper->saveState(after);
        check(bad.fail() && after.str() == before.str(), "Non-atomic state rejection");
    }
}

static void headers()
{
    auto rom = image(8, 16);
    rom[6] = 0x80;
    rom[7] = 0x58;
    Cartridge cart(rom);
    check(cart.isValid() && cart.getMirrorMode() == MirrorMode::HORIZONTAL, "NES 2.0");
    for (int i : {6, 8, 10, 11, 14})
    {
        auto bad = rom;
        bad[i] |= i == 6 ? 8 : i == 8 ? 16
                                      : 1;
        check(!Cartridge(bad).isValid(), "Invalid NES 2.0 header");
    }
    for (int flag : {2, 4})
    {
        auto bad = image();
        bad[6] |= flag;
        if (flag == 4)
            bad.insert(bad.begin() + 16, 512, 0);
        check(!Cartridge(bad).isValid(), "Battery or trainer");
    }
    for (const auto &bad : {image(1, 8), image(3, 8), image(16, 8), image(8, 0), image(8, 3), image(8, 32)})
        check(!Cartridge(bad).isValid(), "Invalid ROM size");
    rom = image();
    rom.pop_back();
    check(!Cartridge(rom).isValid(), "Truncated CHR");
    rom.resize(16 + 131071);
    check(!Cartridge(rom).isValid(), "Truncated PRG");
}

static void boot(const char *path)
{
    auto cart = std::make_shared<FixtureCartridge>(path);
    auto nes = std::make_unique<NES>();
    check(cart->getMapperId() == 88 && nes->insertCartridge(cart), "Mapper 88 load");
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
    advance(240);
    auto &pad = nes->getJoysticks().controller1;
    pad.setButton(IO::BUTTON_START, true);
    advance(8);
    pad.setButton(IO::BUTTON_START, false);
    advance(352);
    const auto *pixels = nes->getPpu().getFrameBuffer();
    check(std::any_of(pixels, pixels + 256 * 240, [&](auto p)
                      { return p != pixels[0]; }),
          "Blank video");
    std::stringstream snapshot;
    check(nes->saveState(snapshot), "Snapshot");
    advance(60);
    std::ostringstream expected, replay;
    check(nes->saveState(expected) && nes->loadState(snapshot), "Restore");
    advance(60);
    check(nes->saveState(replay) && replay.str() == expected.str(), "Replay mismatch");
    std::cout << "Mapper 88 " << cart->getRomHash() << " video and replay OK\n";
}

int main(int argc, char **argv)
try
{
    banks();
    states();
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