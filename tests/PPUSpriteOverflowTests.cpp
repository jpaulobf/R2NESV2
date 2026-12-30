#include "Core/PPU/PPU.h"
#include "TestFixtures.h"
#include <sstream>
#include <stdexcept>

using namespace R2NES::Core;

static void check(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

static void testOverflow(bool unlimited, int spriteCount, uint8_t mask, bool tall)
{
    PPU ppu;
    ppu.reset();
    ppu.setUnlimitedSprites(unlimited);
    // Um frame completo com rendering desligado libera as escritas após reset.
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.clearFrameComplete();

    ppu.cpuWrite(0x2003, 0);
    for (int sprite = 0; sprite < 64; ++sprite)
    {
        ppu.cpuWrite(0x2004, sprite < spriteCount ? 40 : 0xFF);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, 0);
    }
    ppu.cpuWrite(0x2000, tall ? 0x20 : 0);
    ppu.cpuWrite(0x2001, mask);
    // O primeiro sprite está fora de faixa antes da scanline 41.
    for (int dot = 0; dot < 40 * 341; ++dot)
        ppu.clock();
    check((ppu.cpuRead(0x2002) & 0x20) == 0, "Overflow before sprites are in range");
    for (int dot = 0; dot < 4 * 341; ++dot)
        ppu.clock();
    const bool expected = spriteCount > 8 && (mask & 0x18) != 0;
    check(((ppu.cpuRead(0x2002) & 0x20) != 0) == expected, "Sprite overflow mismatch");
    check(((ppu.cpuRead(0x2002) & 0x20) != 0) == expected, "Status read cleared overflow");

    // Mesmo desligando rendering, o flag permanece até o pré-render seguinte.
    ppu.cpuWrite(0x2001, 0);
    while (!ppu.isFrameComplete())
        ppu.clock();
    check(((ppu.cpuRead(0x2002) & 0x20) != 0) == expected, "Overflow did not persist to vblank");
    // De scanline 241/dot 2 até processar pré-render/dot 1.
    for (int dot = 0; dot < 20 * 341; ++dot)
        ppu.clock();
    check((ppu.cpuRead(0x2002) & 0x20) == 0, "Pre-render did not clear overflow");
}

static void testOverflowFlagPhaseAndState(bool unlimited)
{
    PPU ppu;
    ppu.reset();
    ppu.setUnlimitedSprites(unlimited);
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int sprite = 0; sprite < 64; ++sprite)
    {
        ppu.cpuWrite(0x2004, sprite < 9 ? 40 : 0xFF);
        for (int byte = 0; byte < 3; ++byte)
            ppu.cpuWrite(0x2004, 0);
    }
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x18);
    for (int dot = 0; dot < 40 * 341 + 130; ++dot)
        ppu.clock();
    check((ppu.cpuRead(0x2002, true) & 0x20) == 0, "overflow set before ninth sprite evaluation");
    ppu.clock(); // Dot 130: a avaliação encontra o nono sprite.
    check((ppu.cpuRead(0x2002, true) & 0x20) == 0, "overflow exposed on evaluation dot");
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    ppu.clock();
    check((ppu.cpuRead(0x2002, true) & 0x20) != 0, "overflow missing on next dot");
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "pending overflow state rejected");
    check((ppu.cpuRead(0x2002, true) & 0x20) == 0, "restored overflow appeared early");
    ppu.clock();
    check((ppu.cpuRead(0x2002, true) & 0x20) != 0, "restored overflow did not appear");
}

static void testCpuStatusReadPhase()
{
    for (int offset = 0; offset < 3; ++offset)
    {
        std::vector<uint8_t> rom(16 + 16384, 0xEA);
        std::fill_n(rom.begin(), 16, 0);
        rom[0] = 'N';
        rom[1] = 'E';
        rom[2] = 'S';
        rom[3] = 0x1A;
        rom[4] = 1;
        rom[16] = 0xAD;
        rom[17] = 0x02;
        rom[18] = 0x20; // LDA $2002
        rom[16 + 0x3FFC] = 0;
        rom[16 + 0x3FFD] = 0x80;
        FixtureNES nes("");
        auto cartridge = std::make_shared<FixtureCartridge>(rom);
        check(cartridge->isValid() && nes.insertCartridge(cartridge), "status read fixture failed");
        auto &cpu = nes.getCpu();
        auto &ppu = nes.getPpu();
        while (!cpu.complete())
            cpu.clock();
        for (int i = 0; i < 3; ++i)
            cpu.clock(); // A próxima leitura da CPU é $2002.
        for (int dot = 0; dot < 262 * 341; ++dot)
            ppu.clock();
        ppu.cpuWrite(0x2003, 0);
        for (int sprite = 0; sprite < 64; ++sprite)
        {
            ppu.cpuWrite(0x2004, sprite < 9 ? 40 : 0xFF);
            for (int byte = 0; byte < 3; ++byte)
                ppu.cpuWrite(0x2004, 0);
        }
        for (int dot = 0; dot < 341; ++dot)
            ppu.clock();
        ppu.cpuWrite(0x2001, 0x18);
        for (int dot = 0; dot < 260 * 341 + 340 + offset; ++dot)
            ppu.clock();
        check((ppu.cpuRead(0x2002, true) & 0xA0) == 0xA0, "status fixture did not set both flags");
        nes.step(false);
        check((cpu.a & 0xA0) == (offset == 0 ? 0xA0 : 0x80), "CPU sampled status flags at wrong phases");
        check((ppu.cpuRead(0x2002, true) & 0x80) == 0, "CPU status read did not clear vblank");
    }
}

static void testCpuOamReadPhase()
{
    std::vector<uint8_t> rom(16 + 16384, 0xEA);
    std::fill_n(rom.begin(), 16, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    rom[16] = 0xAD;
    rom[17] = 0x04;
    rom[18] = 0x20; // LDA $2004
    rom[16 + 0x3FFC] = 0;
    rom[16 + 0x3FFD] = 0x80;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "OAM read fixture failed");
    auto &cpu = nes.getCpu();
    auto &ppu = nes.getPpu();
    while (!cpu.complete())
        cpu.clock();
    for (int i = 0; i < 3; ++i)
        cpu.clock();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    ppu.cpuWrite(0x2004, 0x80);
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    ppu.cpuWrite(0x2001, 0x18);
    for (int dot = 0; dot < 64; ++dot)
        ppu.clock();
    check(ppu.cpuRead(0x2004, true) == 0xFF, "OAM read fixture was not in clear phase");
    nes.step(false);
    check(cpu.a == 0x80, "CPU did not sample OAM near the end of the read cycle");
}

static void testCpuPpuDataReadDuringRendering(bool firstSpriteFetch)
{
    std::vector<uint8_t> rom(16 + 16384, 0xEA);
    std::fill_n(rom.begin(), 16, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    rom[6] = 1; // Nametables $2000 e $2400 independentes.
    rom[16] = 0xAD;
    rom[17] = 0x07;
    rom[18] = 0x20; // LDA $2007
    rom[16 + 0x3FFC] = 0;
    rom[16 + 0x3FFD] = 0x80;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "PPUDATA read fixture failed");
    auto &cpu = nes.getCpu();
    auto &ppu = nes.getPpu();
    while (!cpu.complete())
        cpu.clock();
    for (int i = 0; i < 3; ++i)
        cpu.clock();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    if (firstSpriteFetch)
    {
        ppu.ppuWrite(0x2000, 0x12);
        ppu.ppuWrite(0x2400, 0xB5);
    }
    else
    {
        for (int addr = 0; addr < 0x2000; ++addr)
            ppu.ppuWrite(addr, 0x24);
        for (int addr = 0x2000; addr < 0x3000; ++addr)
            ppu.ppuWrite(addr, 0x24);
    }
    // O pré-render permanece em blanking, portanto não há dot omitido.
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x08);
    for (int dot = 0; dot < (firstSpriteFetch ? 253 : 64); ++dot)
        ppu.clock();
    check(ppu.cpuRead(0x2007, true) == 0, "PPUDATA buffer fixture was not empty");
    nes.step(false); // O buffer continua antigo enquanto a leitura externa está pendente.
    check(cpu.a == 0 && ppu.cpuRead(0x2007, true) == 0, "PPUDATA buffer was filled too early");
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        ppu.clock();
        ppu.clock();
        check(ppu.cpuRead(0x2007, true) == 0, "PPUDATA buffer filled before the read phase");
        ppu.clock();
        check(ppu.cpuRead(0x2007, true) == (firstSpriteFetch ? 0xB5 : 0x24),
              "PPUDATA buffer did not capture the rendering fetch");
    };
    finish();
    checkpoint.seekg(0);
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "pending PPUDATA read state rejected");
    finish();
}

static void testAleReadCollision(bool collide)
{
    std::vector<uint8_t> rom(16 + 16384, 0xEA);
    std::fill_n(rom.begin(), 16, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    rom[16] = 0xAD;
    rom[17] = 0x07;
    rom[18] = 0x20; // LDA $2007
    rom[16 + 0x3FFC] = 0;
    rom[16 + 0x3FFD] = 0x80;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "ALE collision fixture failed");
    auto &cpu = nes.getCpu();
    auto &ppu = nes.getPpu();
    while (!cpu.complete())
        cpu.clock();
    for (int i = 0; i < 3; ++i)
        cpu.clock();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    for (int i = 0; i < 960; ++i)
        ppu.ppuWrite(0x2000 + i, 2);
    for (int i = 0; i < 64; ++i)
        ppu.ppuWrite(0x23C0 + i, 0xA5);
    // O valor da busca anterior e o dado no endereço híbrido são iguais:
    // o feedback ALE/READ tem um ponto estável que não depende de analógico.
    ppu.ppuWrite(0x00A5, 0xA5);
    ppu.ppuWrite(0x3F00, 0x0F);
    for (int palette = 0; palette < 4; ++palette)
        ppu.ppuWrite(0x3F01 + palette * 4, 0x30);
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x0A);
    for (int dot = 0; dot < (collide ? 64 : 63); ++dot)
        ppu.clock();
    nes.step(false);
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        for (int dot = 0; dot < 3; ++dot)
            ppu.clock();
        check(ppu.cpuRead(0x2007, true) == 0xA5, "ALE collision returned the wrong PPUDATA buffer");
        for (int dot = 0; dot < 25; ++dot)
            ppu.clock();
        const auto *frame = ppu.getFrameBuffer();
        check((frame[84] != frame[85]) == collide && (!collide || frame[86] == frame[84]),
              "ALE/READ timing did not produce the expected background pixels");
    };
    finish();
    checkpoint.seekg(0);
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "ALE collision pending state rejected");
    finish();
}

static void testDeferredOamCorruption(bool enableInVblank)
{
    PPU ppu;
    ppu.reset();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 256; ++i)
        ppu.cpuWrite(0x2004, static_cast<uint8_t>(0x40 + i / 8));
    const auto original = ppu.getOamMemory();
    ppu.cpuWrite(0x2001, 0x18);
    // A renderização fica ativa antes da scanline 0; este quadro pula um dot.
    for (int dot = 0; dot < 340 + 13; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0);
    for (int dot = 0; dot < 5; ++dot)
        ppu.clock();
    check(ppu.getOamMemory() == original, "OAM corrupted before rendering resumed");
    // A linha de origem pode mudar durante o blanking.
    ppu.cpuWrite(0x2003, 0x10);
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        if (enableInVblank)
            for (int dot = 0; dot < 241 * 341; ++dot)
                ppu.clock();
        ppu.cpuWrite(0x2001, 0x18);
        for (int dot = 0; dot < (enableInVblank ? 10 : 3); ++dot)
            ppu.clock();
        check(ppu.getOamMemory() == original, "OAM corrupted before the next OAM2 access");
        for (int dot = 0; dot < (enableInVblank ? 20 * 341 : 4); ++dot)
            ppu.clock();
        auto expected = original;
        for (int i = 0; i < 8; ++i)
            expected[7 * 8 + i] = original[2 * 8 + i];
        check(ppu.getOamMemory() == expected, "OAM row copy selected incorrect source or destination");
    };
    finish();
    checkpoint.seekg(0);
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "pending OAM corruption state rejected");
    finish();
}

static void testOamWriteAlignment(bool preRender, uint8_t address)
{
    PPU ppu;
    ppu.reset();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 256; ++i)
        ppu.cpuWrite(0x2004, (i == 0) ? 0x65 : (i == 4) ? 0x95
                                                        : 0xFF);
    ppu.cpuWrite(0x2001, 0x18);
    // Este pré-render omite o último dot com rendering habilitado.
    for (int dot = 0; dot < (preRender ? 10 : 340); ++dot)
        ppu.clock();
    if (!preRender)
        check(ppu.cpuRead(0x2004, true) == 0xFF,
              "dot zero did not expose the previous secondary OAM latch");
    ppu.cpuWrite(0x2003, address);
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        ppu.cpuWrite(0x2004, 0x12);
        ppu.cpuWrite(0x2001, 0);
        for (int dot = 0; dot < 5; ++dot)
            ppu.clock();
        check(ppu.cpuRead(0x2004, true) == (address == 0xFF ? 0x65 : 0x95),
              "rendering OAM write did not align the incremented address");
        check(ppu.getOamMemory()[0] == 0x65 && ppu.getOamMemory()[4] == 0x95,
              "rendering OAM write changed primary OAM");
    };
    finish();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "OAM write alignment state rejected");
    finish();
}

static void testOamEvaluationAfterWrap(bool overflow)
{
    PPU ppu;
    ppu.reset();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 256; ++i)
    {
        uint8_t value = 0xFF;
        if (overflow)
        {
            if (i < 32 && (i & 3) == 0)
                value = 0;
            if (i == 39 * 4 + 3)
                value = 0;
            if (i == 40 * 4)
                value = 0x90;
            if (i == 40 * 4 + 1)
                value = 0x91;
            if (i == 40 * 4 + 2)
                value = 0x82;
            if (i == 40 * 4 + 3)
                value = 0x83;
            if (i == 41 * 4)
                value = 0xB0;
        }
        else
        {
            if (i == 0)
                value = 0x80;
            if (i == 4)
                value = 0x84;
            if (i == 63 * 4)
                value = 0x55;
        }
        ppu.cpuWrite(0x2004, value);
    }
    // O pré-render é executado com rendering desligado para não omitir dots.
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x18);
    for (int dot = 0; dot < 193; ++dot)
        ppu.clock();
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        const auto sample = [&](uint8_t expected)
        {
            ppu.clock();
            check(ppu.cpuRead(0x2004, true) == expected,
                  "wrong OAM bus value after evaluation completion");
        };
        if (overflow)
        {
            for (uint8_t value : {0x90, 0, 0x91, 0, 0x82, 0, 0, 0, 0xB0})
                sample(value);
        }
        else
        {
            for (uint8_t value : {0x80, 0x55, 0x84, 0x55})
                sample(value);
        }
    };
    finish();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "completed OAM evaluation state rejected");
    finish();
}

static void testMisalignedEvaluation(bool rejectY, bool rejectX)
{
    PPU ppu;
    ppu.reset();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 256; ++i)
    {
        uint8_t value = 0xFF;
        if (i == 1)
            value = rejectY ? 0x80 : 0;
        if (i == 2 || i == 3)
            value = 0;
        if (i == 4)
            value = rejectX ? 0x80 : 0;
        if (i == 5)
            value = 0x55;
        ppu.cpuWrite(0x2004, value);
    }
    ppu.cpuWrite(0x2001, 0x18);
    for (int dot = 0; dot < 341 + 60; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 1);
    for (int dot = 0; dot < 5; ++dot)
        ppu.clock();
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        // A próxima leitura da OAM ocorre depois do candidato Y ou do X.
        for (int dot = 0; dot < (rejectY ? 3 : 9); ++dot)
            ppu.clock();
        const uint8_t expected = rejectY ? (rejectX ? 0x80 : 0)
                                         : (rejectX ? 0x80 : 0x55);
        check(ppu.cpuRead(0x2004, true) == expected,
              "misaligned evaluation read the wrong next OAM byte");
    };
    finish();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "misaligned evaluation state rejected");
    finish();
}

static void testSecondaryOamReadAfterFetch(bool interruptFetch)
{
    PPU ppu;
    ppu.reset();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int sprite = 0; sprite < 64; ++sprite)
    {
        const uint8_t y = interruptFetch ? (sprite < 8 ? sprite : 0xFF)
                                         : (sprite == 63 ? 0x5A : 0xFF);
        ppu.cpuWrite(0x2004, y);
        ppu.cpuWrite(0x2004, static_cast<uint8_t>(sprite * 32 + 1));
        ppu.cpuWrite(0x2004, static_cast<uint8_t>(sprite * 32 + 2));
        ppu.cpuWrite(0x2004, static_cast<uint8_t>(sprite * 32 + 3));
    }
    // Evita o dot omitido no pré-render e liga antes da linha examinada.
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x18);
    if (!interruptFetch)
    {
        for (int dot = 0; dot < 324; ++dot)
            ppu.clock();
        check(ppu.cpuRead(0x2004, true) == 0x5A,
              "last rejected Y was not visible from secondary OAM");
        return;
    }

    for (int dot = 0; dot < 7 * 341 + 268; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0);
    for (int dot = 0; dot < 18; ++dot)
        ppu.clock();
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        ppu.cpuWrite(0x2001, 0x18);
        for (int dot = 0; dot < 38; ++dot)
            ppu.clock();
        check(ppu.cpuRead(0x2004, true) == 6,
              "secondary OAM fetch address did not pause with rendering");
    };
    finish();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "interrupted OAM fetch state rejected");
    finish();
}

static void testFrozenSecondaryOamIncrement(bool clearBeforeFetch)
{
    PPU ppu;
    ppu.reset();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int sprite = 0; sprite < 64; ++sprite)
    {
        ppu.cpuWrite(0x2004, sprite < 8 ? 40 : 0xFF);
        ppu.cpuWrite(0x2004, 0x21);
        ppu.cpuWrite(0x2004, 0x42);
        ppu.cpuWrite(0x2004, 0x63);
    }
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x18);
    for (int dot = 0; dot < 40 * 341 + 230; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0);
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        // Reativar antes do dot 255 libera o contador; manter o blanking
        // até a próxima busca preserva o congelamento da OAM cheia.
        const int wait = clearBeforeFetch ? 20 : 341 - 230 + 254;
        for (int dot = 0; dot < wait; ++dot)
            ppu.clock();
        ppu.cpuWrite(0x2001, 0x18);
        const int beforeFetch = clearBeforeFetch ? 7 : 3;
        for (int dot = 0; dot < beforeFetch; ++dot)
            ppu.clock();
        const uint8_t normal[] = {40, 0x21, 0x42, 0x63};
        for (int phase = 0; phase < 4; ++phase)
        {
            ppu.clock();
            check(ppu.cpuRead(0x2004, true) == (clearBeforeFetch ? normal[phase] : 40),
                  "secondary OAM increment freeze/release mismatch");
        }
    };
    finish();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "frozen OAM state rejected");
    finish();
}

static void testFrozenSecondaryOamAfterFetch(bool clearAt339)
{
    PPU ppu;
    ppu.reset();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2003, 0);
    for (int sprite = 0; sprite < 64; ++sprite)
    {
        ppu.cpuWrite(0x2004, sprite < 8 ? 40 : 0xFF);
        ppu.cpuWrite(0x2004, 0x21);
        ppu.cpuWrite(0x2004, 0x42);
        ppu.cpuWrite(0x2004, 0x63);
    }
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x18);
    const int disableDot = clearAt339 ? 340 : 325;
    for (int dot = 0; dot < 40 * 341 + disableDot; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0);
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        for (int dot = 0; dot < 341 - disableDot + 254; ++dot)
            ppu.clock();
        ppu.cpuWrite(0x2001, 0x18);
        for (int dot = 0; dot < 3; ++dot)
            ppu.clock();
        const uint8_t normal[] = {40, 0x21, 0x42, 0x63};
        for (int phase = 0; phase < 4; ++phase)
        {
            ppu.clock();
            check(ppu.cpuRead(0x2004, true) == (clearAt339 ? normal[phase] : 40),
                  "secondary OAM fetch overflow freeze/release mismatch");
        }
    };
    finish();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "OAM fetch overflow state rejected");
    finish();
}

static void testHybridNametableAddress()
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "hybrid address fixture failed");
    auto &ppu = nes.getPpu();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    // Apenas o tile 2 tem pixels opacos; ele está no endereço híbrido $2801.
    for (int row = 0; row < 8; ++row)
        ppu.ppuWrite(2 * 16 + row, 0xFF);
    ppu.ppuWrite(0x2801, 2);
    ppu.ppuWrite(0x3F00, 0x0F);
    ppu.ppuWrite(0x3F01, 0x30);
    ppu.cpuWrite(0x2006, 0x20);
    ppu.cpuWrite(0x2006, 0x00);
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x0A);
    ppu.cpuWrite(0x2006, 0x28);
    for (int dot = 0; dot < 7; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2006, 0x00);
    std::stringstream initial;
    ppu.saveState(initial);
    const auto finish = [&]()
    {
        for (int dot = 0; dot < 40; ++dot)
            ppu.clock();
        const auto *frame = ppu.getFrameBuffer();
        const uint32_t background = frame[4];
        check(frame[23] == background && frame[24] != background,
              "background did not fetch the hybrid nametable address");
    };
    for (int offset = 0; offset < 4; ++offset)
    {
        initial.clear();
        initial.seekg(0);
        ppu.loadState(initial);
        check(bool(initial), "initial address transfer state rejected");
        for (int dot = 0; dot < offset; ++dot)
            ppu.clock();
        std::stringstream checkpoint;
        ppu.saveState(checkpoint);
        finish();
        checkpoint.seekg(0);
        ppu.loadState(checkpoint);
        check(bool(checkpoint), "pending address transfer state rejected");
        finish();
    }
}

struct ScanlineZeroResult
{
    bool pixelAtZero;
    bool pixelAt128;
    bool spriteZeroHit;
};

static ScanlineZeroResult testSpritesOnScanlineZero(bool preserveZero, bool extraFrame)
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "scanline zero fixture failed");
    auto &ppu = nes.getPpu();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.ppuWrite(1 * 16 + 5, 0x80); // Sprite: somente primeiro pixel da linha 5.
    for (int row = 0; row < 8; ++row)
        ppu.ppuWrite(2 * 16 + row, 0xFF);
    for (int i = 0; i < 960; ++i)
        ppu.ppuWrite(0x2000 + i, 2);
    ppu.ppuWrite(0x3F00, 0x0F);
    ppu.ppuWrite(0x3F01, 0x10);
    ppu.ppuWrite(0x3F11, 0x30);
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 64; ++i)
    {
        ppu.cpuWrite(0x2004, i == 0 ? 0 : 0xFF);
        ppu.cpuWrite(0x2004, 1);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, 128);
    }
    ppu.cpuWrite(0x2006, 0x20);
    ppu.cpuWrite(0x2006, 0);
    if (extraFrame)
        for (int dot = 0; dot < 262 * 341; ++dot)
            ppu.clock();
    ppu.cpuWrite(0x2001, 0x1E);
    // Avalia sprite zero na linha 0 e preserva OAM2 ao longo do blanking.
    for (int dot = 0; dot < 341 + 190; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0);
    for (int dot = 0; dot < 5; ++dot)
        ppu.clock();
    const int enableDot = preserveZero ? 70 : 55;
    for (int dot = 0; dot < 261 * 341 - 195 + enableDot; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x1E);
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto finish = [&]()
    {
        for (int dot = 0; dot < 341 + 140; ++dot)
            ppu.clock();
        const auto *frame = ppu.getFrameBuffer();
        const uint32_t bg = frame[64];
        return ScanlineZeroResult{frame[0] != bg, frame[128] != bg,
                                  (ppu.cpuRead(0x2002, true) & 0x40) != 0};
    };
    const auto result = finish();
    checkpoint.seekg(0);
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "scanline zero intermediate state rejected");
    const auto restored = finish();
    check(result.pixelAtZero == restored.pixelAtZero && result.pixelAt128 == restored.pixelAt128 &&
              result.spriteZeroHit == restored.spriteZeroHit,
          "scanline zero changed after restoring a state");
    checkpoint.clear();
    checkpoint.seekg(0);
    ppu.loadState(checkpoint);
    for (int dot = 0; dot < 270; ++dot)
        ppu.clock();
    std::stringstream edge;
    ppu.saveState(edge);
    for (int dot = 0; dot < 211; ++dot)
        ppu.clock();
    const auto edgeResult = ScanlineZeroResult{ppu.getFrameBuffer()[0] != ppu.getFrameBuffer()[64],
                                               ppu.getFrameBuffer()[128] != ppu.getFrameBuffer()[64],
                                               (ppu.cpuRead(0x2002, true) & 0x40) != 0};
    edge.seekg(0);
    ppu.loadState(edge);
    check(bool(edge), "scanline zero edge state rejected");
    for (int dot = 0; dot < 211; ++dot)
        ppu.clock();
    check((ppu.getFrameBuffer()[0] != ppu.getFrameBuffer()[64]) == edgeResult.pixelAtZero &&
              (ppu.getFrameBuffer()[128] != ppu.getFrameBuffer()[64]) == edgeResult.pixelAt128 &&
              ((ppu.cpuRead(0x2002, true) & 0x40) != 0) == edgeResult.spriteZeroHit &&
              edgeResult.pixelAtZero == result.pixelAtZero && edgeResult.pixelAt128 == result.pixelAt128,
          "scanline zero changed after restoring the frame boundary");
    return result;
}

static void testBackgroundPipelineWithSpritesOnly()
{
    // NROM com CHR RAM: o tile de fundo contém pixels claros e escuros.
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES spritesOnly("");
    FixtureNES reference("");
    for (FixtureNES *nes : {&spritesOnly, &reference})
    {
        auto cartridge = std::make_shared<FixtureCartridge>(rom);
        check(cartridge->isValid() && nes->insertCartridge(cartridge), "NROM fixture failed");
        auto &ppu = nes->getPpu();
        for (int dot = 0; dot < 262 * 341; ++dot)
            ppu.clock(); // Libera os registradores após o reset.
        for (int row = 0; row < 8; ++row)
            ppu.ppuWrite(row, 0x96);
        ppu.ppuWrite(0x3F00, 0x0F);
        ppu.ppuWrite(0x3F01, 0x30);
        ppu.cpuWrite(0x2001, nes == &spritesOnly ? 0x10 : 0x18);
        for (int dot = 0; dot < 341 + 50; ++dot)
            ppu.clock();
    }

    // O fundo volta a ficar visível no meio da linha. Seus pixels seguintes
    // devem coincidir com os de uma PPU cujo fundo esteve sempre habilitado.
    spritesOnly.getPpu().cpuWrite(0x2001, 0x18);
    for (int dot = 0; dot < 12; ++dot)
    {
        spritesOnly.getPpu().clock();
        reference.getPpu().clock();
    }
    const auto *actual = spritesOnly.getPpu().getFrameBuffer();
    const auto *expected = reference.getPpu().getFrameBuffer();
    bool sawBothColors = false;
    for (int x = 54; x < 61; ++x)
    {
        check(actual[x] == expected[x], "background pipeline stopped with sprites only");
        sawBothColors |= expected[x] != expected[54];
    }
    check(sawBothColors, "background fixture did not produce a varied pattern");
}

static void testBackgroundSerialInput()
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "serial input fixture failed");
    auto &ppu = nes.getPpu();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    ppu.ppuWrite(0x3F00, 0x0F);
    ppu.ppuWrite(0x3F02, 0x30);
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x0A);
    for (int dot = 0; dot < 341 + 62; ++dot)
        ppu.clock();
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    const auto render = [&]()
    {
        ppu.cpuWrite(0x2001, 0);
        for (int dot = 0; dot < 3; ++dot)
            ppu.clock();
        ppu.cpuWrite(0x2001, 0x0A);
        for (int dot = 0; dot < 45; ++dot)
            ppu.clock();
        const auto *frame = ppu.getFrameBuffer();
        const uint32_t background = frame[256 + 50];
        const uint32_t serialPixel = PPU::getSystemPalette()[0x30];
        bool foundSerialPixel = false;
        for (int x = 62; x < 105; ++x)
            foundSerialPixel |= frame[256 + x] == serialPixel;
        check(background != serialPixel && foundSerialPixel,
              "background high-plane serial input did not reach a visible pixel");
    };
    render();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "background serial input state rejected");
    render();
}

static void testSpriteStartAtDot339(bool disableAt339)
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "sprite fixture failed");
    auto &ppu = nes.getPpu();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    for (int row = 0; row < 8; ++row)
        ppu.ppuWrite(row, 0xFF);
    ppu.ppuWrite(0x3F00, 0x0F);
    ppu.ppuWrite(0x3F11, 0x30);
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 64; ++i)
    {
        ppu.cpuWrite(0x2004, i == 0 ? 0 : 0xFF);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, 128);
    }
    ppu.cpuWrite(0x2001, 0x14);
    // No dot 330 da linha 0, a busca do sprite da linha 1 já terminou.
    for (int dot = 0; dot < 341 + 330; ++dot)
        ppu.clock();
    if (disableAt339)
        ppu.cpuWrite(0x2001, 0);
    for (int dot = 0; dot < 12; ++dot)
        ppu.clock(); // Processa dot 339 e entra na linha 1.
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    ppu.cpuWrite(0x2001, 0x14);
    for (int dot = 0; dot < 140; ++dot)
        ppu.clock();
    const auto *frame = ppu.getFrameBuffer();
    const uint32_t early = frame[256 + 5], atX = frame[256 + 128], background = frame[256 + 30];
    check(disableAt339 ? early != background && atX == background
                       : early == background && atX != background,
          "sprite X start did not follow rendering at dot 339");
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "sprite dot 339 state rejected");
    ppu.cpuWrite(0x2001, 0x14);
    for (int dot = 0; dot < 140; ++dot)
        ppu.clock();
    frame = ppu.getFrameBuffer();
    check(frame[256 + 5] == early && frame[256 + 128] == atX,
          "sprite dot 339 state did not restore");
}

static void testSpriteBlanking(bool blankAfterStart)
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "sprite blanking fixture failed");
    auto &ppu = nes.getPpu();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    for (int row = 0; row < 8; ++row)
        ppu.ppuWrite(row, 0xFF);
    ppu.ppuWrite(0x3F00, 0x0F);
    ppu.ppuWrite(0x3F11, 0x30);
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 64; ++i)
    {
        ppu.cpuWrite(0x2004, i == 0 ? 0 : 0xFF);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, blankAfterStart ? 31 : 100);
    }
    ppu.cpuWrite(0x2001, 0x14);
    for (int dot = 0; dot < 2 * 341 + 32; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0);
    for (int dot = 0; dot < 30; ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0x14);
    for (int dot = 0; dot < 90; ++dot)
        ppu.clock();
    const auto *frame = ppu.getFrameBuffer();
    const uint32_t background = frame[256 + 20];
    if (blankAfterStart)
        check(frame[256 + 66] != background, "sprite shifter did not pause during blanking");
    else
        check(frame[256 + 100] != background && frame[256 + 130] == background,
              "sprite X counter stopped during blanking");
}

static void testSpriteSurvivesBlankLines(bool interruptFetch)
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "stale sprite fixture failed");
    auto &ppu = nes.getPpu();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    for (int row = 0; row < 8; ++row)
        ppu.ppuWrite(row, 0xFF);
    ppu.ppuWrite(0x3F00, 0x0F);
    ppu.ppuWrite(0x3F11, 0x30);
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 64; ++i)
    {
        ppu.cpuWrite(0x2004, i == 0 ? 0 : 0xFF);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, 0);
        ppu.cpuWrite(0x2004, interruptFetch ? 255 : 48);
    }
    ppu.cpuWrite(0x2001, 0x14);
    if (interruptFetch)
    {
        for (int dot = 0; dot < 341 + 265; ++dot)
            ppu.clock();
        std::stringstream duringFetch;
        ppu.saveState(duringFetch);
        for (int dot = 0; dot < 100; ++dot)
            ppu.clock();
        std::stringstream expected;
        ppu.saveState(expected);
        ppu.loadState(duringFetch);
        check(bool(duringFetch), "sprite fetch state rejected");
        for (int dot = 0; dot < 100; ++dot)
            ppu.clock();
        std::stringstream actual;
        ppu.saveState(actual);
        check(actual.str() == expected.str(), "sprite fetch state did not restore");
        duringFetch.clear();
        duringFetch.seekg(0);
        ppu.loadState(duringFetch);
        check(bool(duringFetch), "sprite fetch state could not be restored twice");
        for (int dot = 0; dot < 341 - 265; ++dot)
            ppu.clock();
    }
    for (int dot = 0; dot < (interruptFetch ? 257 : 2 * 341); ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2001, 0);
    for (int dot = 0; dot < (interruptFetch ? 73 : 3 * 341 + 330); ++dot)
        ppu.clock();
    std::stringstream checkpoint;
    ppu.saveState(checkpoint);
    auto finish = [&]()
    {
        ppu.cpuWrite(0x2001, 0x14);
        for (int dot = 0; dot < 341; ++dot)
            ppu.clock();
        const auto *frame = ppu.getFrameBuffer();
        const int line = interruptFetch ? 2 : 5;
        check(frame[line * 256] != frame[line * 256 + 20], "sprite shifter lost across blank scanlines");
    };
    finish();
    ppu.loadState(checkpoint);
    check(bool(checkpoint), "stale sprite state rejected");
    finish();
}

static void testSpriteResizeDuringFetch(bool flip, bool resizeBeforeFetch)
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1A;
    rom[4] = 1;
    FixtureNES nes("");
    auto cartridge = std::make_shared<FixtureCartridge>(rom);
    check(cartridge->isValid() && nes.insertCartridge(cartridge), "sprite resize fixture failed");
    auto &ppu = nes.getPpu();
    for (int dot = 0; dot < 262 * 341; ++dot)
        ppu.clock();
    // Na linha 12, o sprite de Y=0 usa a linha 12. Em 8x8 ela
    // corresponde à linha 4 do tile 2, ou à linha 3 com flip vertical.
    ppu.ppuWrite(2 * 16 + 4, 0x80);
    ppu.ppuWrite(2 * 16 + 3, 0x40);
    ppu.ppuWrite(3 * 16 + 4, 0x40);
    ppu.ppuWrite(0x3F00, 0x0F);
    ppu.ppuWrite(0x3F11, 0x30);
    ppu.cpuWrite(0x2003, 0);
    for (int i = 0; i < 64; ++i)
    {
        ppu.cpuWrite(0x2004, i == 0 ? 0 : 0xFF);
        ppu.cpuWrite(0x2004, 2);
        ppu.cpuWrite(0x2004, flip ? 0x80 : 0);
        ppu.cpuWrite(0x2004, 32);
    }
    ppu.cpuWrite(0x2000, 0x20);
    ppu.cpuWrite(0x2001, 0x14);
    for (int dot = 0; dot < 13 * 341 + (resizeBeforeFetch ? 260 : 262); ++dot)
        ppu.clock();
    ppu.cpuWrite(0x2000, 0);
    for (int dot = 0; dot < 341; ++dot)
        ppu.clock();
    const auto *frame = ppu.getFrameBuffer();
    const uint32_t background = frame[13 * 256 + 20];
    const bool pixel0 = frame[13 * 256 + 32] != background;
    const bool pixel1 = frame[13 * 256 + 33] != background;
    const bool expectFirst = !flip && resizeBeforeFetch;
    check(pixel0 == expectFirst && pixel1 != expectFirst,
          "sprite resize fetched an incorrect pattern row");
}

int main()
{
    try
    {
        for (bool unlimited : {false, true})
            for (bool tall : {false, true})
                for (uint8_t mask : {0x00, 0x08, 0x10, 0x18})
                    for (int count : {8, 9, 64})
                        testOverflow(unlimited, count, mask, tall);
        testBackgroundPipelineWithSpritesOnly();
        const auto frameA = testSpritesOnScanlineZero(true, false);
        const auto frameB = testSpritesOnScanlineZero(true, true);
        check(frameA.spriteZeroHit && frameB.spriteZeroHit, "preserved sprite zero did not hit on scanline zero");
        check(frameA.pixelAtZero != frameB.pixelAtZero && frameA.pixelAt128 != frameB.pixelAt128 &&
                  frameA.pixelAtZero != frameA.pixelAt128 && frameB.pixelAtZero != frameB.pixelAt128,
              "odd-frame skip did not move the first sprite pixel to x=0");
        const auto cleared = testSpritesOnScanlineZero(false, false);
        check(!cleared.spriteZeroHit && (cleared.pixelAtZero || cleared.pixelAt128),
              "pre-render did not clear sprite zero identity while preserving sprite pixels");
        testHybridNametableAddress();
        testBackgroundSerialInput();
        testOverflowFlagPhaseAndState(false);
        testOverflowFlagPhaseAndState(true);
        testCpuStatusReadPhase();
        testCpuOamReadPhase();
        testCpuPpuDataReadDuringRendering(false);
        testCpuPpuDataReadDuringRendering(true);
        testAleReadCollision(false);
        testAleReadCollision(true);
        testDeferredOamCorruption(false);
        testDeferredOamCorruption(true);
        for (bool preRender : {false, true})
            for (uint8_t address : {0x01, 0x02, 0x03, 0xFF})
                testOamWriteAlignment(preRender, address);
        testOamEvaluationAfterWrap(false);
        testOamEvaluationAfterWrap(true);
        testMisalignedEvaluation(true, true);
        testMisalignedEvaluation(false, true);
        testMisalignedEvaluation(false, false);
        testSecondaryOamReadAfterFetch(false);
        testSecondaryOamReadAfterFetch(true);
        testFrozenSecondaryOamIncrement(false);
        testFrozenSecondaryOamIncrement(true);
        testFrozenSecondaryOamAfterFetch(false);
        testFrozenSecondaryOamAfterFetch(true);
        testSpriteStartAtDot339(false);
        testSpriteStartAtDot339(true);
        testSpriteBlanking(false);
        testSpriteBlanking(true);
        testSpriteSurvivesBlankLines(false);
        testSpriteSurvivesBlankLines(true);
        for (bool flip : {false, true})
            for (bool before : {false, true})
                testSpriteResizeDuringFetch(flip, before);
        std::cout << "PPU sprite overflow tests passed\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}