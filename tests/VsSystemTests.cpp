#include "TestFixtures.h"
#include <set>
#include <stdexcept>

using namespace R2NES::Core;

static void check(bool result, const char *reason)
{
    if (!result)
        throw std::runtime_error(reason);
}

static std::vector<uint8_t> image(unsigned mapper, uint8_t model, uint8_t device = 4)
{
    const unsigned prg = mapper == 99 ? 2 : 8;
    const unsigned chr = mapper == 99 ? 2 : 8;
    std::vector<uint8_t> rom(16);
    std::copy_n("NES\x1A", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[6] = (mapper << 4) | 8;
    rom[7] = (mapper & 0xF0) | 9;
    rom[10] = 5;
    rom[13] = model;
    rom[15] = device;
    for (unsigned i = 0; i < prg * 2; ++i)
        rom.insert(rom.end(), 8192, i);
    for (unsigned i = 0; i < chr * 8; ++i)
        rom.insert(rom.end(), 1024, i);
    return rom;
}

static void panel()
{
    for (const char *crc : {"98E3C75A", "7CFF0F84"})
    {
        VsSystem vs(crc, false, 0, 0, false);
        check(vs.mario && vs.ppu == 5 && vs.dip == 0x10 && !vs.swapped, "legacy Mario");
        check(VsSystem(crc, true, 3, 5, false).ppu == 3, "header priority");
    }
    NES nes;
    auto cart = std::make_shared<Cartridge>(image(99, 5));
    check(nes.insertCartridge(cart) && cart->vsSystem(), "VS load");
    auto &vs = *cart->vsSystem();
    auto &bus = nes.getBus();
    auto &pads = nes.getJoysticks();
    auto latch = [&]
    {
        bus.cpuWrite(0x4016, 5);
        bus.clockControllerStrobe();
        bus.cpuWrite(0x4016, 4);
        bus.clockControllerStrobe();
    };
    vs.dip = 0xA7;
    vs.service = true;
    pads.controller1.setButton(IO::BUTTON_A, true);
    pads.controller1.setButton(IO::BUTTON_SELECT, true);
    pads.controller2.setButton(IO::BUTTON_SELECT, true);
    pads.controller2.setButton(IO::BUTTON_START, true);
    latch();
    check(nes.cpuRead(0x4016) == 0x7D && bus.cpuRead(0x4016) == 0x7D, "coins, service, DIP, peek");
    check(bus.cpuRead(0x4017) == 0xA4, "upper DIP");
    check(nes.getPpu().ppuRead(0) == 8, "OUT2 and controller latch");
    bus.cpuWrite(0x6001, 0xB5);
    check(bus.cpuRead(0x7801) == 0xB5, "dedicated work RAM");
    vs.swapped = true;
    latch();
    check(!(bus.cpuRead(0x4016) & 1) && (bus.cpuRead(0x4017) & 1), "stick swap");
    bus.cpuRead(0x4017);
    check(bus.cpuRead(0x4017) & 1, "start stays on physical port");
    bus.cpuWrite(0x4020, 1);
    check(nes.cpuRead(0x4060) & 1, "meter mirror");
    pads.port2Device = IO::DeviceType::Zapper;
    bus.setZapperTrigger(true);
    latch();
    unsigned report = 0;
    for (unsigned i = 0; i < 8; ++i)
        report = (report << 1) | (bus.cpuRead(0x4016) & 1);
    check(report == 9, "dark Vs. gun report");
    nes.reset();
    check(vs.dip == 0xA7 && nes.cpuRead(0x6001) == 0xB5, "reset kept physical switches and RAM");
    auto ordinary = image(2, 0);
    ordinary[5] = 0;
    ordinary[6] = 0x20;
    ordinary[7] = 8;
    ordinary[10] = 0;
    ordinary[11] = 7;
    ordinary.resize(16 + 8 * 16384);
    check(nes.insertCartridge(std::make_shared<Cartridge>(ordinary)) && !bus.cart->vsSystem(), "panel leaked");
}

static void video()
{
    NES nes;
    auto cart = std::make_shared<Cartridge>(image(99, 5));
    check(nes.insertCartridge(cart), "RGB PPU load");
    auto &ppu = nes.getPpu();
    auto &vs = *cart->vsSystem();
    check(ppu.activePalette()[0] == 0xFF926D00 && ppu.activePalette()[4] == 0xFF000000, "2C04-0004");
    check(vs.palette(2)[4] == 0xFF00FF00, "RGB emphasis");
    ppu.ppuWrite(0x3F00, 0);
    ppu.videoOutput(true);
    for (int i = 0; i < 262 * 341; ++i)
        ppu.clock();
    check(ppu.getFrameBuffer()[0] == 0xFF926D00, "GPU raster RGB");
    ppu.videoOutput(false);
    vs.ppu = 9;
    check((ppu.cpuRead(0x2002, true) & 63) == 0x3D, "2C05-02 status");
    vs.ppu = 10;
    check((ppu.cpuRead(0x2002) & 31) == 0x1C, "2C05-03 status");
    vs.ppu = 11;
    check((ppu.cpuRead(0x2002) & 31) == 0x1B, "2C05-04 status");
    ppu.cpuWrite(0x2008, 0xE0);
    check(ppu.activePalette()[0] == 0xFFFFFFFF, "2C05 mask register swap");
    check(!Cartridge(image(99, 0x55)).isValid(), "dual header silently treated as UniSystem");
}

static void boards()
{
    for (int id : {1, 67, 75, 206})
    {
        Cartridge cart(image(id, id == 206 ? 0x24 : 3));
        check(cart.isValid() && cart.getMirrorMode() == MirrorMode::FOUR_SCREEN, "daughterboard load");
        uint8_t value = 0;
        cart.ppuWrite(0x2800, 99, 0);
        check(cart.ppuPeek(0x3800, value, 0) && value == 99, "external VRAM");
        cart.cpuWrite(0x6000, 45, 0);
        check(cart.cpuRead(0x6800, value) && value == 45, "board memory");
        if (id == 1)
            continue;
        if (id == 206)
        {
            cart.cpuWrite(0x8000, 6, 0);
            cart.cpuWrite(0x8001, 4, 0);
            cart.cpuWrite(0x8000, 0, 0);
            cart.cpuWrite(0x8001, 9, 0);
            check(cart.cpuRead(0x5E00, value) && !value, "serial reset");
            check(cart.cpuRead(0x5E01, value, true) && value == 255, "serial peek");
            check(cart.cpuRead(0x5E01, value) && value == 255, "serial read");
            std::stringstream state;
            cart.saveState(state);
            cart.cpuRead(0x5E01, value);
            cart.loadState(state);
            check(cart.cpuRead(0x5E01, value) && value == 0xBF, "serial state");
        }
        else if (id == 75)
        {
            cart.cpuWrite(0x8000, 4, 0);
            cart.cpuWrite(0xE000, 2, 0);
        }
        else
        {
            cart.cpuWrite(0xF800, 2, 0);
            cart.cpuWrite(0x8800, 4, 0);
            cart.cpuWrite(0xC800, 0, 0);
            cart.cpuWrite(0xC800, 1, 0);
            cart.cpuWrite(0xD800, 16, 0);
            cart.tick();
            check(!cart.getIrqFlag(), "early IRQ");
            cart.tick();
            check(cart.getIrqFlag(), "IRQ underflow");
            cart.cpuWrite(0x8000, 0, 0);
            check(!cart.getIrqFlag(), "IRQ ack");
        }
        check(cart.cpuRead(0x8000, value) && value == 4, "PRG select");
        check(cart.cpuRead(0xFFFF, value) && value == 15, "fixed vectors");
        check(cart.ppuRead(0, value, 0) && value == 8, "CHR select");
    }
}

static void smoke(const char *path)
{
    FixtureNES nes("");
    nes.setCheatDirectory("");
    check(nes.insertCartridge(path) && nes.getBus().cart->vsSystem(), "Vs. ROM rejected");
    nes.reset();
    auto &pad = nes.getJoysticks().controller1;
    const auto crc = nes.getBus().cart->getRomHash();
    const int coin = crc == "74F713B4" || crc == "FFBEF374" ? 1700 : 250;
    for (int frame = 1; frame <= coin + 500; ++frame)
    {
        pad.setButton(IO::BUTTON_SELECT, frame >= coin && frame < coin + 5);
        pad.setButton(IO::BUTTON_START, frame >= coin + 100 && frame < coin + 106);
        while (!nes.isFrameComplete())
            nes.step(false);
        nes.clearFrameComplete();
        if (frame == coin + 20)
        {
            std::stringstream state;
            check(nes.saveState(state), "save");
            for (int i = 0; i < 1000; ++i)
                nes.step(false);
            check(nes.loadState(state), "restore");
        }
    }
    const auto *pixels = nes.getPpu().getFrameBuffer();
    std::set<uint32_t> colors(pixels, pixels + 256 * 240);
    std::cout << crc << " after coin and start: " << colors.size() << " colors\n";
    check(colors.size() > 3, "blank video");
}

int main(int argc, char **argv)
try
{
    panel();
    video();
    boards();
    for (int i = 1; i < argc; ++i)
        smoke(argv[i]);
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << std::endl;
    return 1;
}