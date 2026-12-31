#include "Core/Bus/Bus.h"
#include "Core/Cartridge/Cartridge.h"
#include "Core/PPU/PPU.h"
#include "Core/Cartridge/Mappers/Mapper099.h"
#include "TestFixtures.h"
#include <set>
#include <stdexcept>

using namespace R2NES::Core;

static void check(bool result, const char *message)
{
    if (!result)
        throw std::runtime_error(message);
}

static std::vector<uint8_t> image(unsigned pages, unsigned chr = 2)
{
    std::vector<uint8_t> rom{'N', 'E', 'S', 0x1A, uint8_t(pages / 2), uint8_t(chr), 0x30, 0x61};
    rom.resize(16);
    if (pages & 1)
    {
        rom[4] = (13 << 2) | (pages >> 1);
        rom[7] |= 8;
        rom[9] = 15;
        rom[10] = 5;
    }
    for (unsigned i = 0; i < pages; ++i)
        rom.insert(rom.end(), 8192, 0x10 + i);
    for (unsigned i = 0; i < chr; ++i)
        rom.insert(rom.end(), 8192, 0x40 + i);
    return rom;
}

static void banking(unsigned pages)
{
    auto cart = std::make_shared<Cartridge>(image(pages));
    check(cart->isValid() && cart->getMapperId() == 99, "load mapper 99");
    Bus bus;
    bus.setCartridge(cart);
    PPU ppu;
    ppu.connectBus(&bus);
    check(ppu.ppuRead(0) == 0x40 && bus.cpuRead(0x8000) == 0x10, "initial banks");
    bus.cpuWrite(0x4016, 0xFB);
    check(bus.getControllerStrobeOutput() && ppu.ppuRead(0) == 0x40, "D0 without D2");
    bus.cpuWrite(0x4016, 4);
    check(!bus.getControllerStrobeOutput() && ppu.ppuRead(0x1FFF) == 0x41, "D2 without D0");
    bus.cpuWrite(0x8000, 0);
    bus.cpuWrite(0x4017, 0);
    ppu.ppuWrite(0, 0);
    check(ppu.ppuRead(0) == 0x41 && bus.cpuRead(0x9FFF) == (pages > 4 ? 0x14 : 0x10), "bank switch");
    check(bus.cpuRead(0xA000) == 0x11 && bus.cpuRead(0xFFFF) == 0x13, "fixed banks");
    check(cart->getMirrorMode() == MirrorMode::FOUR_SCREEN, "four-screen");
    for (unsigned i = 0; i < 4; ++i)
        ppu.ppuWrite(0x2000 + i * 1024, 10 + i);
    for (unsigned i = 0; i < 4; ++i)
        check(ppu.ppuRead(0x3000 + i * 1024) == 10 + i, "independent nametables");
    bus.cpuWrite(0x6000, 37);
    std::stringstream state;
    cart->getMapper()->saveState(state);
    cart->getMapper()->reset();
    check(ppu.ppuRead(0) == 0x40 && bus.cpuRead(0x8000) == 0x10, "reset");
    ppu.ppuWrite(0x2800, 0);
    bus.cpuWrite(0x6000, 0);
    auto bytes = state.str();
    std::stringstream truncated(bytes.substr(0, bytes.size() - 1));
    cart->getMapper()->loadState(truncated);
    check(!truncated && ppu.ppuRead(0) == 0x40 && ppu.ppuRead(0x2800) == 0, "partial state");
    cart->getMapper()->loadState(state);
    check(state && ppu.ppuRead(0) == 0x41 && ppu.ppuRead(0x2800) == 12, "restore");
    check(bus.cpuRead(0x7800) == 37, "mirrored Vs. work RAM");
}

static void dualSystem()
{
    Mapper099 balloon(4, 2, false, Mapper099::Peer::BalloonFight);
    Mapper099 baseball(4, 1, false, Mapper099::Peer::Baseball);
    uint32_t mapped = 0;
    uint8_t value = 0;
    auto exchange = [&](Mapper099 &mapper, uint16_t addr, uint8_t request, uint8_t response)
    {
        mapper.cpuMapWrite(0x4016, mapped, 2, 0);
        check(!mapper.getIrqFlag(), "IRQ release");
        mapper.cpuMapWrite(addr, mapped, request, 0);
        mapper.cpuMapWrite(0x4016, mapped, 0, 0);
        check(mapper.getIrqFlag() && mapper.cpuMapRead(addr, mapped, value) && value == response, "peer handshake");
    };
    exchange(balloon, 0x6220, 0x55, 0xAA);
    exchange(balloon, 0x60FF, 0x11, 0x88);
    exchange(balloon, 0x6000, 0x55, 0xAA);
    exchange(baseball, 0x6009, 0, 0x80);
    baseball.cpuMapWrite(0x6031, mapped, 1, 0);
    for (int i = 0; i < 179; ++i)
        exchange(baseball, 0x600A, 1, 0);
    check(baseball.cpuMapRead(0x603E, mapped, value) && !value, "early demo");
    std::stringstream state;
    baseball.saveState(state);
    baseball.reset();
    check(!baseball.getIrqFlag(), "IRQ reset");
    baseball.loadState(state);
    check(state && baseball.getIrqFlag(), "IRQ state");
    exchange(baseball, 0x600A, 1, 0);
    check(baseball.cpuMapRead(0x603E, mapped, value) && value == 1, "demo readiness");
    baseball.cpuMapWrite(0x4016, mapped, 4, 0);
    check(baseball.ppuMapRead(0, mapped, value, 0) && !mapped, "single Baseball CHR");

    Bus bus;
    IO::Joysticks pads;
    bus.connectJoysticks(&pads);
    bus.setCartridge(std::make_shared<Cartridge>(image(4)));
    bus.cpuWrite(0x4016, 0xE0);
    check(!(bus.cpuRead(0x4016) & 0xFE) && !(bus.cpuRead(0x4017) & 0xFE), "floating coin/DIP inputs");
    pads.controller1.setButton(IO::BUTTON_SELECT, true);
    check(bus.cpuRead(0x4016, true) & 0x20, "coin input");
    pads.controller1.setButton(IO::BUTTON_SELECT, false);
    pads.controller1.setButton(IO::BUTTON_START, true);
    bus.cpuWrite(0x4016, 1);
    bus.clockControllerStrobe();
    bus.cpuWrite(0x4016, 0);
    bus.clockControllerStrobe();
    bus.cpuRead(0x4016);
    bus.cpuRead(0x4016);
    check((bus.cpuRead(0x4016) & 0x21) == 1, "cabinet start");
}

static void smoke(const char *path)
{
    FixtureNES nes("");
    nes.setCheatDirectory("");
    check(nes.insertCartridge(path) && nes.getBus().cart->getMapperId() == 99, "load VS ROM");
    nes.reset();
    unsigned active = 0, peak = 0;
    for (int frame = 1; frame <= 1800; ++frame)
    {
        while (!nes.isFrameComplete())
            nes.step(false);
        nes.clearFrameComplete();
        if (frame == 100)
        {
            std::stringstream state;
            check(nes.saveState(state), "save");
            for (int i = 0; i < 1000; ++i)
                nes.step(false);
            check(nes.loadState(state), "restore");
        }
        if (frame % 30 == 0)
        {
            const auto *pixels = nes.getPpu().getFrameBuffer();
            std::set<uint32_t> colors(pixels, pixels + 256 * 240);
            peak = std::max(peak, static_cast<unsigned>(colors.size()));
            active += colors.size() >= 4;
        }
    }
    std::cout << nes.getBus().cart->getRomHash() << " 1800 frames, " << active
              << "/60 samples with 4+ colors, peak " << peak << std::endl;
    check(active >= 5, "no sustained video");

    FixtureNES game("");
    game.setCheatDirectory("");
    check(game.insertCartridge(path), "reload");
    game.reset();
    auto &pad = game.getJoysticks().controller1;
    for (int frame = 1; frame <= 300; ++frame)
    {
        pad.setButton(IO::BUTTON_SELECT, frame >= 65 && frame <= 68);
        pad.setButton(IO::BUTTON_START, frame >= 110 && frame <= 115);
        while (!game.isFrameComplete())
            game.step(false);
        game.clearFrameComplete();
    }
    const auto *pixels = game.getPpu().getFrameBuffer();
    std::set<uint32_t> colors(pixels, pixels + 256 * 240);
    std::cout << "After coin and start: " << colors.size() << " colors" << std::endl;
    check(colors.size() >= 8, "coin/start sequence");
}

int main(int argc, char **argv)
try
{
    dualSystem();
    for (int i = 1; i < argc; ++i)
        smoke(argv[i]);
    for (unsigned pages : {4, 5, 6})
        banking(pages);
    for (unsigned pages : {1, 2, 3})
    {
        Cartridge cart(image(pages, 1));
        uint8_t data = 0;
        check(cart.isValid() && !cart.cpuRead(0x8000, data), "empty PRG socket");
        check(cart.cpuRead(0xFFFF, data) && data == 0x10 + pages - 1, "upper PRG");
        cart.cpuWrite(0x4016, 4, 0);
        check(!cart.ppuRead(0, data, 0), "empty CHR socket");
    }
    auto rom = image(4);
    rom.pop_back();
    check(!Cartridge(rom).isValid(), "truncated CHR");
    rom.resize(1024);
    check(!Cartridge(rom).isValid(), "truncated PRG");
    check(!Cartridge(image(8)).isValid() && !Cartridge(image(4, 0)).isValid(), "invalid sizes");
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << std::endl;
    return 1;
}