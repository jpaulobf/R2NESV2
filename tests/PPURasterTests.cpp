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

static std::string capture(bool layers, bool unlimited, bool tiles, bool sprites, bool graySprite = false)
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
    nes->getJoysticks().port2Device = IO::DeviceType::Zapper;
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
    ppu.ppuWrite(0x3f01, 0x01); // Fundo opaco escuro para isolar a luz do sprite.
    ppu.ppuWrite(0x3f11, graySprite ? 0x21 : 0x30);
    ppu.ppuWrite(0x3f15, 0x16);
    // Na linha 42 o flip vertical seleciona a linha 6. O horizontal
    // move o único pixel opaco para a última coluna do sprite.
    ppu.ppuWrite(3 * 16 + 6, 0x80);
    ppu.cpuWrite(0x2003, 0);
    const auto writeSprite = [&](uint8_t y, uint8_t tile, uint8_t attributes, uint8_t x)
    {
        for (uint8_t data : {y, tile, attributes, x})
            ppu.cpuWrite(0x2004, data);
    };
    for (int i = 0; i < 9; ++i)
        writeSprite(40, 1, i & 1 ? 0x20 : 0, 64 + i * 8);
    writeSprite(40, 1, 0x20, 255);
    writeSprite(40, 3, 0xc1, 160);
    writeSprite(40, 1, 0, 160);
    writeSprite(40, 1, 1, 64);
    for (int i = 13; i < 64; ++i)
        writeSprite(0xff, 1, 0, 0);
    ppu.cpuWrite(0x2006, 0x20);
    ppu.cpuWrite(0x2006, 0);
    ppu.cpuWrite(0x2001, graySprite ? 0x1f : 0x1e);
    // Salve com o primeiro sprite em andamento e outros ainda esperando por X.
    constexpr int midLine = 43 * 341 + 68;
    for (int i = 0; i < midLine; ++i)
        ppu.clock();
    std::stringstream duringSprites;
    ppu.saveState(duringSprites);
    auto finishLine = [&]
    {
        for (int i = midLine; i < 44 * 341; ++i)
            ppu.clock();
        std::ostringstream result;
        ppu.saveState(result);
        return result.str();
    };
    const auto expected = finishLine();
    check(ppu.cpuRead(0x2002, true) & 0x40, "Sprite zero missed");
    if (graySprite)
        check(ppu.getFrameBuffer()[42 * 256 + 66] == PPU::getSystemPalette()[0x20], "Grayscale sprite");
    else
        check(ppu.getZapperLightSense() == sprites, "Zapper light mismatch");
    std::stringstream partial;
    ppu.saveState(partial);
    if (layers)
    {
        const auto *dots = ppu.videoOutput(true);
        check(bool(dots[42 * 256 + 66] & VideoDot::SpriteVisible) == sprites, "Missing sprite sample");
        check(bool(dots[42 * 256 + 74] & VideoDot::BehindBackground) == sprites, "Missing priority");
        check(bool(dots[42 * 256 + 128] & VideoDot::SpriteVisible) == (sprites && unlimited), "Ninth sprite");
        check(bool(dots[42 * 256 + 255] & VideoDot::BehindBackground) == (sprites && unlimited), "Extra sprite at right edge");
        if (unlimited && sprites)
        {
            const auto *line = dots + 42 * 256;
            check(((line[64] >> 8) & 63) == 0x30, "Extra sprite covered a hardware sprite");
            check(((line[160] >> 8) & 63) == 0x30, "Transparent extra sprite blocked the next one");
            check(((line[167] >> 8) & 63) == 0x16, "Extra sprite flips or OAM priority");
        }
    }
    // O snapshot guarda cores resolvidas. Confira as camadas antes de restaurar.
    ppu.loadState(duringSprites);
    check(bool(duringSprites) && finishLine() == expected, "Sprite counters changed after mid-line restore");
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

static void restoreMaskTransition()
{
    auto ppu = std::make_unique<PPU>();
    ppu->reset();
    for (int i = 0; i < 262 * 341; ++i)
        ppu->clock();
    ppu->cpuWrite(0x2001, 0x08);
    ppu->clock();
    ppu->cpuWrite(0x2001, 0x18);
    ppu->clock();
    std::stringstream pending;
    ppu->saveState(pending);
    auto advance = [&]
    {
        for (int i = 0; i < 8; ++i)
            ppu->clock();
        std::ostringstream result;
        ppu->saveState(result);
        return result.str();
    };
    const auto expected = advance();
    ppu->loadState(pending);
    check(bool(pending), "Loading pending PPUMASK writes");
    check(advance() == expected, "Restoring overlapping PPUMASK writes changed PPU state");
}

static void checkBackgroundPlanes()
{
    std::vector<uint8_t> rom(16 + 16384);
    std::copy_n("NES", 3, rom.begin());
    rom[3] = 0x1a;
    rom[4] = 1;
    for (int fineX = 0; fineX < 8; ++fineX)
    {
        auto nes = std::make_unique<FixtureNES>("");
        check(nes->insertCartridge(std::make_shared<FixtureCartridge>(rom)), "NROM background");
        auto &ppu = nes->getPpu();
        for (int i = 0; i < 262 * 341; ++i)
            ppu.clock();
        ppu.videoOutput(true);
        for (int row = 0; row < 8; ++row)
        {
            ppu.ppuWrite(row, 0x96);
            ppu.ppuWrite(row + 8, 0x5c);
        }
        // Quatro paletas sucessivas, cada uma cobrindo dois tiles.
        ppu.ppuWrite(0x23c0, 0x04);
        ppu.ppuWrite(0x23c1, 0x0e);
        for (int i = 0; i < 16; ++i)
            ppu.ppuWrite(0x3f00 + i, i);
        ppu.cpuWrite(0x2005, fineX);
        ppu.cpuWrite(0x2005, 0);
        ppu.cpuWrite(0x2001, 0x0a);
        for (int i = 0; i < 3 * 341 + 80; ++i)
            ppu.clock();
        const auto *dots = ppu.videoOutput(true) + 2 * 256;
        for (int x = 0; x + fineX < 64; ++x)
        {
            const int pos = x + fineX;
            const int bit = 7 - (pos & 7);
            const int color = ((0x96 >> bit) & 1) | (((0x5c >> bit) & 1) << 1);
            const unsigned expected = color ? (pos / 16) * 4 + color : 0;
            check((dots[x] & 63) == expected, "Background plane or fine X mismatch");
            check(bool(dots[x] & VideoDot::BackgroundOpaque) == (color != 0), "Background opacity");
        }
    }
}

static void checkColorMask(bool layers, bool pal)
{
    auto ppu = std::make_unique<PPU>();
    ppu->setPAL(pal);
    ppu->reset();
    ppu->videoOutput(layers);
    for (int i = 0; i < (pal ? 313 : 263) * 341; ++i)
        ppu->clock();
    ppu->ppuWrite(0x3f00, 0x21);
    ppu->ppuWrite(0x3f04, 0x36);
    ppu->ppuWrite(0x3f05, 0x16);
    const auto *palette = PPU::getSystemPalette();
    // Alterna a máscara na mesma linha. A resolução tardia deve preservar cada dot.
    ppu->clock();
    for (int mask : {0, 1, 0x20, 0x40, 0x80, 0xe0, 0x21})
    {
        ppu->cpuWrite(0x2001, mask);
        ppu->clock();
    }
    ppu->cpuWrite(0x2001, 0);
    ppu->cpuWrite(0x2006, 0x3f);
    ppu->cpuWrite(0x2006, 0x05);
    ppu->clock();
    ppu->cpuWrite(0x2001, 1);
    ppu->clock();
    ppu->cpuWrite(0x2006, 0x3f);
    ppu->cpuWrite(0x2006, 0x14);
    ppu->clock();
    ppu->cpuWrite(0x2006, 0x3f);
    ppu->cpuWrite(0x2006, 0x00);
    ppu->cpuWrite(0x2001, 0x09);
    for (int i = 0; i < 32; ++i)
        ppu->clock();

    const auto *p = ppu->getFrameBuffer();
    check(p[0] == palette[0x21] && p[1] == palette[0x20] && p[32] == palette[0x20], "Grayscale at pixel time");
    check(p[7] == palette[0x16] && p[8] == palette[0x10], "Forced blank palette override");
    check(p[9] == palette[0x30], "Forced blank should read the mirrored palette entry");
    const auto channel = [](uint32_t color, int shift)
    { return (color >> shift) & 255; };
    for (int i = 0; i < 3; ++i)
    {
        const auto tinted = p[2 + (pal && i < 2 ? 1 - i : i)];
        for (int j = 0; j < 3; ++j)
        {
            const auto base = channel(p[0], 16 - 8 * j);
            const auto actual = channel(tinted, 16 - 8 * j);
            check(i == j ? actual == base : actual < base, "NTSC/PAL color emphasis");
            check(channel(p[5], 16 - 8 * j) < base, "All emphasis bits should darken");
        }
    }
    check(p[6] != p[1] && p[6] != p[2], "Grayscale and emphasis combined");
    check(ppu->ppuRead(0x3f00) == 0x21, "Mask changed palette RAM");
}

int main()
try
{
    PPU::setSystemPalette(PaletteType::DEFAULT);
    for (bool layers : {false, true})
        for (bool pal : {false, true})
            checkColorMask(layers, pal);
    checkBackgroundPlanes();
    for (bool layers : {false, true})
        capture(layers, false, true, true, true);
    restoreMaskTransition();
    for (bool unlimited : {false, true})
        for (bool tiles : {false, true})
            for (bool sprites : {false, true})
                check(capture(false, unlimited, tiles, sprites) == capture(true, unlimited, tiles, sprites),
                      "Layer composition changed the image or PPU state");
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}