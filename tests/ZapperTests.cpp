#include "TestFixtures.h"
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;

static void check(bool result, const char *reason)
{
    if (!result)
        throw std::runtime_error(reason);
}

static void advance(PPU &ppu, int dots)
{
    while (dots-- > 0)
        ppu.clock();
}

// Forced blank permite controlar a luz de cada dot sem depender de uma ROM.
static void start(FixtureNES &nes, bool layers = false, bool pal = false)
{
    auto &ppu = nes.getPpu();
    nes.setPAL(pal);
    check(nes.isPAL() == pal, "Wrong region for Zapper timing");
    ppu.reset();
    ppu.videoOutput(layers);
    ppu.ppuWrite(0x3f00, 0x0f);
    advance(ppu, (pal ? 313 : 263) * 341);
    nes.getJoysticks().port2Device = IO::DeviceType::Zapper;
}

static void pulse(FixtureNES &nes, bool layers, bool pal, int color, int mask, int lines)
{
    start(nes, layers, pal);
    auto &ppu = nes.getPpu();
    ppu.setZapperPos(12, 0);
    ppu.cpuWrite(0x2001, mask);
    ppu.ppuWrite(0x3f00, color);
    advance(ppu, 11);
    check(!ppu.getZapperLightSense(), "Light before the beam reached the lens");
    advance(ppu, 5);
    ppu.ppuWrite(0x3f00, 0x0f);
    ppu.cpuWrite(0x2001, 0);
    int duration = 0;
    while (ppu.getZapperLightSense() && duration < 27 * 341)
    {
        ppu.clock();
        ++duration;
    }
    if (duration != lines * 341)
    {
        std::cerr << (pal ? "PAL" : "NTSC") << (layers ? " layers" : " RGB")
                  << " color $" << std::hex << color << " mask $" << mask << std::dec
                  << " expected " << lines * 341 << " dots, measured " << duration << '\n';
        throw std::runtime_error("Wrong light duration");
    }
}

static void edges(FixtureNES &nes)
{
    auto &ppu = nes.getPpu();
    for (auto [x, y] : {std::pair{-1, -1}, {-1, 0}, {0, -1}, {256, 0}, {0, 240}})
    {
        start(nes);
        ppu.setZapperPos(x, y);
        ppu.ppuWrite(0x3f00, 0x30);
        advance(ppu, y == 240 ? 240 * 341 : 341);
        check(!ppu.getZapperLightSense(), "Offscreen aim detected light");
    }
    start(nes);
    ppu.ppuWrite(0x3f00, 0x30);
    nes.getJoysticks().port2Device = IO::DeviceType::Gamepad;
    ppu.setZapperPos(0, 0);
    advance(ppu, 341);
    check(!ppu.getZapperLightSense(), "Gamepad recorded light");
    nes.getJoysticks().port2Device = IO::DeviceType::Zapper;
    nes.getBus().setZapperTrigger(true);
    ppu.setZapperPos(0, 0);
    advance(ppu, 4);
    check((nes.getBus().cpuRead(0x4017) & 0x18) == 0x10, "Lit corner or trigger");
    ppu.setZapperPos(-1, -1);
    check((nes.getBus().cpuRead(0x4017) & 0x18) == 0x18, "Invalid aim kept light or lost trigger");
    nes.getBus().setZapperTrigger(false);

    start(nes);
    ppu.setZapperPos(255, 239);
    advance(ppu, 239 * 341);
    ppu.ppuWrite(0x3f00, 0x30);
    advance(ppu, 257);
    ppu.ppuWrite(0x3f00, 0x0f);
    advance(ppu, 26 * 341 - 1);
    check(ppu.getZapperLightSense(), "Frame boundary cleared light");
    advance(ppu, 1);
    check(!ppu.getZapperLightSense(), "Pulse did not expire after VBlank");

    // Ative o rendering após o último pixel para atravessar o pré-render
    // ímpar com um dot a menos. O tempo óptico continua em clocks da PPU.
    start(nes);
    advance(ppu, (262 + 239) * 341);
    ppu.setZapperPos(255, 239);
    ppu.ppuWrite(0x3f00, 0x30);
    advance(ppu, 257);
    ppu.ppuWrite(0x3f00, 0x0f);
    ppu.cpuWrite(0x2001, 0x08);
    advance(ppu, 26 * 341 - 1);
    check(ppu.getZapperLightSense(), "Short pre-render expired light early");
    advance(ppu, 1);
    check(!ppu.getZapperLightSense(), "Short pre-render expired light late");
}

static void snapshots(FixtureNES &nes)
{
    start(nes);
    auto &ppu = nes.getPpu();
    ppu.setZapperPos(12, 0);
    std::stringstream dark, partial, lit;
    check(nes.saveState(dark), "Saving dark state");
    ppu.ppuWrite(0x3f00, 0x30);
    advance(ppu, 12);
    check(!ppu.getZapperLightSense(), "One isolated white pixel triggered the sensor");
    check(nes.saveState(partial), "Saving partial exposure");
    advance(ppu, 1);
    check(ppu.getZapperLightSense(), "Missing accumulated light");
    ppu.ppuWrite(0x3f00, 0x0f);
    advance(ppu, 341);
    check(nes.saveState(lit), "Saving active sensor");
    std::ostringstream raw;
    ppu.saveState(raw);
    check(nes.loadState(dark) && !ppu.getZapperLightSense(), "Dark state inherited light");
    ppu.setZapperPos(-1, -1);
    check(nes.loadState(lit) && ppu.getZapperLightSense(), "Restoring light");
    advance(ppu, 18 * 341 - 1);
    check(ppu.getZapperLightSense(), "Restored timer expired early");
    advance(ppu, 1);
    check(!ppu.getZapperLightSense(), "Restored timer expired late");
    ppu.setZapperPos(128, 128);
    check(nes.loadState(partial), "Restoring partial exposure");
    advance(ppu, 1);
    check(ppu.getZapperLightSense(), "Restoring partial exposure lost charge");
    auto invalid = raw.str();
    invalid.back() = static_cast<char>(0xff);
    std::istringstream malformed(invalid);
    ppu.loadState(malformed);
    check(!malformed, "Excessive charge accepted");
    auto bytes = raw.str();
    bytes.pop_back();
    std::istringstream truncated(bytes);
    ppu.loadState(truncated);
    check(!truncated, "Truncated sensor state accepted");
}

int main()
try
{
    std::vector<uint8_t> rom(16 + 16384);
    std::copy_n("NES", 3, rom.begin());
    rom[3] = 0x1a;
    rom[4] = 1;
    rom[10] = 1; // iNES dual: testar a Zapper em NTSC e PAL.
    auto nes = std::make_unique<FixtureNES>("");
    check(nes->insertCartridge(std::make_shared<FixtureCartridge>(rom)), "NROM");
    edges(*nes);
    for (bool layers : {false, true})
        for (bool pal : {false, true})
        {
            for (auto palette : {PaletteType::DEFAULT, PaletteType::SMOOTH, PaletteType::NESTOPIA,
                                 PaletteType::WAVEBEAM, PaletteType::NEON})
            {
                PPU::setSystemPalette(palette);
                pulse(*nes, layers, pal, 0x20, 0, 26);
                pulse(*nes, layers, pal, 0x0f, 0, 0);
                pulse(*nes, layers, pal, 0x00, 0, 19);
                pulse(*nes, layers, pal, 0x10, 0, 24);
            }
            pulse(*nes, layers, pal, 0x21, 0, 24);
            pulse(*nes, layers, pal, 0x21, 1, 26);
            pulse(*nes, layers, pal, 0x20, 0xe0, 19);
            pulse(*nes, layers, pal, 0x2a, 0x20, pal ? 24 : 19);
            pulse(*nes, layers, pal, 0x2a, 0x40, pal ? 19 : 24);
        }
    snapshots(*nes);
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}