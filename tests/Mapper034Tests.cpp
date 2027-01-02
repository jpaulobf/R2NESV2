#include "TestFixtures.h"
#include "Core/Cartridge/Mappers/Mapper034.h"
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;
using Bytes = std::vector<uint8_t>;

static void check(bool result, const char *why)
{
    if (!result)
        throw std::runtime_error(why);
}

static Bytes image(unsigned prg, unsigned chr, int sub = -1)
{
    Bytes rom(16);
    std::copy_n("NES\x1a", 4, rom.begin());
    rom[4] = prg;
    rom[5] = chr;
    rom[6] = 0x20;
    rom[7] = 0x20;
    if (sub >= 0)
    {
        rom[7] |= 8;
        rom[8] = sub << 4;
        rom[10] = sub == 1 || (sub == 0 && chr > 1) ? 7 : 0;
        rom[11] = chr ? 0 : 7;
    }
    for (unsigned i = 0; i < prg / 2; ++i)
    {
        rom.insert(rom.end(), 32768, 0x10 + i);
        rom[rom.size() - 2] = 0xFF;
        rom[rom.size() - 1] = i ^ 3;
    }
    for (unsigned i = 0; i < chr * 2; ++i)
        rom.insert(rom.end(), 4096, 0x40 + i);
    return rom;
}

static void bnrom()
{
    for (int sub : {-1, 0, 2})
    {
        Cartridge cart(image(8, 0, sub));
        check(cart.isValid() && cart.getMapperId() == 34 && cart.getMirrorMode() == MirrorMode::HORIZONTAL, "BNROM");
        uint8_t d = 0;
        check(!cart.cpuRead(0x6000, d) && !cart.cpuWrite(0x7FFD, 3, 0), "BNROM RAM");
        check(cart.ppuWrite(0x1FFF, 0xAB, 0), "CHR RAM");
        for (unsigned i = 0; i < 4; ++i)
        {
            check(cart.cpuWrite(0xFFFE, i, 0) && cart.cpuRead(0x8000, d) && d == 0x10 + i, "BNROM bank");
            check(cart.cpuWrite(0xFFFF, 0xFE, 0) && cart.cpuRead(0xFFFD, d) && d == 0x10 + ((i ^ 3) & 2),
                  "AND with current PRG");
        }
        check(cart.ppuRead(0x1FFF, d, 0) && d == 0xAB, "CHR RAM retained");
    }
    Cartridge fixed(image(4, 1));
    uint8_t d = 0;
    check(fixed.isValid() && !fixed.ppuWrite(0, 1, 0) && fixed.ppuRead(0x1000, d, 0) &&
              d == 0x41 && !fixed.cpuWrite(0x7FFF, 2, 0),
          "8 KiB fixed CHR ROM");
}

static void nina()
{
    for (int sub : {-1, 0, 1})
    {
        auto rom = image(4, 8, sub);
        rom[6] |= 1;
        Cartridge cart(rom);
        check(cart.isValid() && cart.getMirrorMode() == MirrorMode::VERTICAL, "NINA");
        uint8_t d = 0;
        check(cart.cpuWrite(0x6000, 0xAB, 0) && !cart.cpuWrite(0x8000, 1, 0), "NINA RAM decode");
        for (unsigned i = 0; i < 16; ++i)
        {
            for (unsigned reg = 0; reg < 3; ++reg)
            {
                const uint8_t v = 0xF0 | (reg == 2 ? 15 - i : i);
                check(cart.cpuWrite(0x7FFD + reg, v, 0) && cart.cpuRead(0x7FFD + reg, d, true) && d == v,
                      "NINA register readback");
            }
            check(cart.cpuRead(0x8000, d) && d == 0x10 + (i & 1), "NINA PRG");
            check(cart.ppuPeek(0xFFF, d, 0) && d == 0x40 + i && cart.ppuRead(0x1000, d, 0) &&
                      d == 0x4F - i && !cart.ppuWrite(0, 1, 0),
                  "NINA independent CHR");
        }
        auto mapper = cart.getMapper();
        std::stringstream state;
        mapper->saveState(state);
        mapper->reset();
        cart.cpuWrite(0x6000, 0, 0);
        check(cart.cpuRead(0x8000, d) && d == 0x10, "reset bank");
        mapper->loadState(state);
        check(state && cart.cpuRead(0x8000, d) && d == 0x11 && cart.cpuRead(0x6000, d) && d == 0xAB &&
                  cart.ppuRead(0, d, 0) && d == 0x4F,
              "state restore");
        for (int index : {-1, 0, 1, 2, 3})
        {
            auto bytes = state.str();
            if (index < 0)
                bytes.pop_back();
            else
                bytes[index] = char(255);
            std::istringstream bad(bytes);
            mapper->loadState(bad);
            std::ostringstream after;
            mapper->saveState(after);
            check(bad.fail() && after.str() == state.str(), "invalid state changed mapper");
        }
    }
    Cartridge explicitNina(image(4, 1, 1));
    check(explicitNina.isValid() && explicitNina.cpuWrite(0x7FFE, 1, 0), "NINA submapper overrides size");
}

static void formats()
{
    for (auto rom : {image(8, 0, 1), image(4, 8, 2), image(4, 0, 3), image(16, 0), image(4, 3)})
        check(!Cartridge(rom).isValid(), "invalid board accepted");
    for (int index : {6, 10, 11, 14})
    {
        auto rom = image(8, 0, 2);
        rom[index] ^= index == 6 ? 8 : 1;
        check(!Cartridge(rom).isValid(), "invalid NES 2.0 metadata");
    }
    for (int chr : {0, 8})
    {
        auto rom = image(4, chr);
        rom.pop_back();
        check(!Cartridge(rom).isValid(), "truncated ROM");
    }
    for (bool nina : {false, true})
    {
        Bytes bytes(32);
        std::copy_n("UNIF", 4, bytes.begin());
        auto chunk = [&](const char *id, const Bytes &data)
        {
            bytes.insert(bytes.end(), id, id + 4);
            for (unsigned i = 0; i < 32; i += 8)
                bytes.push_back(uint8_t(data.size() >> i));
            bytes.insert(bytes.end(), data.begin(), data.end());
        };
        const std::string name = nina ? "AVE-NINA-001" : "NES-BNROM";
        chunk("MAPR", Bytes(name.c_str(), name.c_str() + name.size() + 1));
        chunk("MIRR", {1});
        chunk("PRG0", Bytes(65536));
        if (nina)
            chunk("CHR0", Bytes(8192));
        Cartridge cart(bytes);
        check(cart.isValid() && cart.getMapperId() == 34 && cart.ppuWrite(0, 1, 0) == !nina, "UNIF");
        chunk("CHR2", Bytes(8192));
        check(!Cartridge(bytes).isValid(), "UNIF gap");
    }
}

static void variants()
{
    Mapper034 titanic(64, 0, MirrorMode::HORIZONTAL, Mapper034::Board::Titanic);
    uint32_t mapped = 0;
    uint8_t d = 0;
    check(titanic.cpuMapWrite(0x8100, mapped, 31, 0) && titanic.cpuMapRead(0xFFFF, mapped, d) &&
              mapped == 0xFFFFF,
          "Titanic bank 31");
    check(titanic.cpuMapWrite(0x7FFD, mapped, 0xBC, 0) && titanic.getBatteryData().at(0x1FFD) == 0xBC &&
              !titanic.setBatteryData({0}),
          "Titanic battery");
    Mapper034 dragon(8, 4, MirrorMode::VERTICAL, Mapper034::Board::DragonBall);
    check(dragon.cpuMapWrite(0x8000, mapped, 3, 0) && dragon.cpuMapWrite(0x7FFE, mapped, 5, 0) &&
              dragon.cpuMapRead(0x8000, mapped, d) && mapped == 0x18000 &&
              dragon.ppuMapRead(0, mapped, d, 0) && mapped == 0x5000,
          "Dragon Ball trainer banks");
}

int main()
{
    bnrom();
    nina();
    formats();
    variants();
}