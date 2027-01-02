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
    rom[6] = 0x41;
    rom[7] = 0xF0;
    for (unsigned i = 0; i < prg; ++i)
        rom.insert(rom.end(), 16384, i / 2);
    for (unsigned i = 0; i < chr; ++i)
        rom.insert(rom.end(), 8192, 0x40 + i);
    return rom;
}

static void banks()
{
    // Cada linha lista os bancos físicos na ordem dos valores escritos.
    constexpr const char *prg[] = {"0123", "3210", "0213", "3120"};
    constexpr const char *chr[] = {"01234567", "02134657", "01452367", "04152637",
                                   "04261537", "02461357", "76543210", "76543210"};
    Cartridge cart(image());
    check(cart.isValid() && cart.getMapperId() == 244 && cart.getMirrorMode() == MirrorMode::VERTICAL, "iNES");
    uint8_t d = 0;
    check(!cart.cpuRead(0x6000, d) && !cart.cpuWrite(0x7FFF, 1, 0) && !cart.ppuWrite(0, 1, 0), "RAM or CHR write");
    unsigned p = 0, c = 0;
    for (unsigned v = 0; v < 256; ++v)
    {
        if (v & 8)
            c = chr[(v >> 4) & 7][v & 7] - '0';
        else
            p = prg[(v >> 4) & 3][v & 3] - '0';
        check(cart.cpuWrite((v & 1) ? 0xFFFF : 0x8000, v, 0), "Register write");
        check(cart.cpuRead(0x8000, d) && d == p && cart.cpuRead(0xFFFF, d, true) && d == p, "PRG permutation");
        check(cart.ppuRead(0, d, 0) && d == 0x40 + c && cart.ppuPeek(0x1FFF, d, 0) && d == 0x40 + c, "CHR permutation");
    }
    cart.cpuWrite(0x9000, 3, 0);
    cart.cpuWrite(0xBFFF, 0x0F, 0);
    auto mapper = cart.getMapper();
    std::stringstream saved;
    mapper->saveState(saved);
    mapper->reset();
    check(cart.cpuRead(0x8000, d) && d == 0 && cart.ppuRead(0, d, 0) && d == 0x40, "Reset");
    mapper->loadState(saved);
    check(saved && cart.cpuRead(0x8000, d) && d == 3 && cart.ppuRead(0, d, 0) && d == 0x47, "Restore");
    for (auto bytes : {std::string("\x04\x00", 2), std::string("\x00\x08", 2), std::string(1, 0)})
    {
        std::istringstream bad(bytes);
        mapper->loadState(bad);
        std::ostringstream after;
        mapper->saveState(after);
        check(bad.fail() && after.str() == saved.str(), "Invalid state modified banks");
    }
}

static void headers()
{
    auto rom = image(4, 2);
    rom[6] = 0x40;
    rom[7] = 0xF8;
    Cartridge cart(rom);
    uint8_t d = 0;
    check(cart.isValid() && cart.getMirrorMode() == MirrorMode::HORIZONTAL, "NES 2.0");
    check(cart.cpuWrite(0x8000, 3, 0) && cart.cpuWrite(0x8000, 0x0F, 0) &&
              cart.cpuRead(0x8000, d) && d == 1 && cart.ppuRead(0, d, 0) && d == 0x41,
          "Physical bank masks");
    for (int field : {6, 8, 10, 11, 14})
    {
        auto bad = rom;
        bad[field] |= field == 8 ? 16 : field == 6 ? 8
                                                   : 1;
        check(!Cartridge(bad).isValid(), "Unsupported NES 2.0 configuration");
    }
    for (auto bad : {image(16, 8), image(8, 16), image(8, 0), image(6, 8), image(8, 3)})
        check(!Cartridge(bad).isValid(), "Unsupported ROM capacity");
    for (size_t size : {16 + 131072 - 1, 16 + 196608 - 1})
    {
        auto bad = image();
        bad.resize(size);
        check(!Cartridge(bad).isValid(), "Truncated iNES ROM");
    }
}

static void boot(const char *path)
{
    auto cart = std::make_shared<FixtureCartridge>(path);
    auto nes = std::make_unique<NES>();
    check(cart->getMapperId() == 244 && nes->insertCartridge(cart), "Decathlon load");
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
    advance(180);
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
    std::cout << "Mapper 244 " << cart->getRomHash() << " video and replay OK\n";
}

int main(int argc, char **argv)
{
    banks();
    headers();
    for (int i = 1; i < argc; ++i)
        boot(argv[i]);
}