#include "TestFixtures.h"
#include "Common/VideoDot.h"
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;

static void check(bool result, const char *reason)
{
    if (!result)
        throw std::runtime_error(reason);
}

static std::string capture(bool layers, bool unlimited, bool tiles, bool sprites)
{
    std::vector<uint8_t> rom(16 + 16384);
    std::copy_n("NES", 3, rom.begin());
    rom[3] = 0x1a;
    rom[4] = 1;
    auto nes = std::make_unique<FixtureNES>("");
    check(nes->insertCartridge(std::make_shared<FixtureCartridge>(rom)), "NROM");
    auto &ppu = nes->getPpu();
    PPU::setSystemPalette(PaletteType::DEFAULT);
    ppu.setUnlimitedSprites(unlimited);
    ppu.setTilesEnabled(tiles);
    ppu.setSpritesEnabled(sprites);
    ppu.setZapperPos(66, 42);
    for (int i = 0; i < 262 * 341; ++i)
        ppu.clock();
    ppu.clearFrameComplete();
    ppu.videoOutput(layers);
    for (int row = 0; row < 8; ++row)
    {
        ppu.ppuWrite(16 + row, 0xff);
        ppu.ppuWrite(32 + row, 0xf0);
    }
    for (int i = 0; i < 960; ++i)
        ppu.ppuWrite(0x2000 + i, 2);
    ppu.ppuWrite(0x3f00, 0x0f);
    ppu.ppuWrite(0x3f01, 0x10);
    ppu.ppuWrite(0x3f11, 0x30);
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 64; ++i)
    {
        ppu.cpuWrite(0x2004, i < 10 ? 40 : 0xff);
        ppu.cpuWrite(0x2004, 1);
        ppu.cpuWrite(0x2004, i & 1 ? 0x20 : 0);
        ppu.cpuWrite(0x2004, i == 9 ? 255 : 64 + i * 8);
    }
    ppu.cpuWrite(0x2006, 0x20);
    ppu.cpuWrite(0x2006, 0);
    ppu.cpuWrite(0x2001, 0x1e);
    for (int i = 0; i < 44 * 341; ++i)
        ppu.clock();
    check(ppu.cpuRead(0x2002, true) & 0x40, "Sprite zero missed");
    check(ppu.getZapperLightSense() == sprites, "Zapper light mismatch");
    std::stringstream partial;
    ppu.saveState(partial);
    if (layers)
    {
        const auto *dots = ppu.videoOutput(true);
        check(bool(dots[42 * 256 + 66] & VideoDot::SpriteVisible) == sprites, "Missing sprite sample");
        check(bool(dots[42 * 256 + 74] & VideoDot::BehindBackground) == sprites, "Missing priority");
    }
    PPU::setSystemPalette(PaletteType::NEON);
    ppu.ppuWrite(0x3f01, 0x25);
    while (!ppu.isFrameComplete())
        ppu.clock();
    std::ostringstream end;
    ppu.saveState(end);
    ppu.clearFrameComplete();
    ppu.loadState(partial);
    check(bool(partial), "Restoring partial frame");
    std::ostringstream restored;
    ppu.saveState(restored);
    check(partial.str() == restored.str(), "Partial frame changed on load");
    ppu.videoOutput(!layers);
    std::ostringstream switched;
    ppu.saveState(switched);
    check(switched.str() == restored.str(), "Switching output lost pixels");
    ppu.ppuWrite(0x3f01, 0x25);
    while (!ppu.isFrameComplete())
        ppu.clock();
    std::ostringstream replay;
    ppu.saveState(replay);
    check(end.str() == replay.str(), "Resuming in a different mode changed a frame");
    return end.str();
}

int main()
{
    for (bool unlimited : {false, true})
        for (bool tiles : {false, true})
            for (bool sprites : {false, true})
                check(capture(false, unlimited, tiles, sprites) == capture(true, unlimited, tiles, sprites),
                      "Layer composition changed the image or PPU state");
}