#include "Core/PPU/PPU.h"
#include "Core/Memory/StateRead.h"
#include "Core/Bus/Bus.h"
#include "Core/Cartridge/Cartridge.h"
#include "Common/Common.h"
#include "Common/VideoDot.h"
#include <algorithm>
#include <iostream>
#include <utility>

namespace R2NES::Core
{
    VRAM &PPU::getVram()
    {
        // O visualizador deve acessar os mesmos bytes que atendem as nametables.
        if (bus && bus->cart && bus->cart->getMapper())
            if (auto *ciram = bus->cart->getMapper()->getCiram())
                return *ciram;
        return vram;
    }
    namespace
    {
        // Aproximação determinística de ~12 ms em um PPU NTSC (5,37 MHz).
        constexpr uint32_t PpuIoBusDecayDots = 64000;
        // NES NTSC ignora escritas nesses registradores por ~29.658 clocks da CPU.
        constexpr uint32_t PpuRegisterWriteLockoutDots = 29658u * 3u;
        constexpr uint8_t ZapperStateFlag = 0x10;
        constexpr int ZapperMaxDots = 26 * 341;

        // Espalha cada bit do plano CHR para o bit baixo do respectivo pixel.
        constexpr auto patternPlane = []
        {
            std::array<uint32_t, 256> table{};
            for (unsigned value = 0; value < table.size(); ++value)
                for (unsigned bit = 0; bit < 8; ++bit)
                    table[value] |= ((value >> bit) & 1u) << (4 * bit);
            return table;
        }();
    }

    // Paleta de cores padrão do NES (64 cores ARGB)
    // Esta tabela converte o índice de cor (0-63) da Palette RAM em um valor de cor real.
    static const uint32_t nesSystemPalette[64] = {
        0xFF545454, 0xFF001E74, 0xFF081090, 0xFF300088, 0xFF440064, 0xFF5C0030, 0xFF540400, 0xFF3C1800,
        0xFF202A00, 0xFF083A00, 0xFF004000, 0xFF003C00, 0xFF003260, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFF989698, 0xFF084CC4, 0xFF3032EC, 0xFF5C1EE4, 0xFF8814B0, 0xFFA01468, 0xFFB03200, 0xFF8C4400,
        0xFF546000, 0xFF207400, 0xFF087C00, 0xFF007A28, 0xFF006C90, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFECEEE8, 0xFF4C9AEC, 0xFF787CEC, 0xFFB062EC, 0xFFE454EC, 0xFFEC58B4, 0xFFEC6A5C, 0xFFD48820,
        0xFFA0AA00, 0xFF74C400, 0xFF4CD020, 0xFF38CC6C, 0xFF38B4CC, 0xFF3E3E3E, 0xFF000000, 0xFF000000,
        0xFFFCFCFC, 0xFFA4D2FC, 0xFFB8B8FC, 0xFFD8A8FC, 0xFFF8A4FC, 0xFFF8A8D8, 0xFFF8B4B4, 0xFFF0C090,
        0xFFD8D470, 0xFFC4E470, 0xFFB0EC90, 0xFFA4ECAF, 0xFFA4E2FC, 0xFFB8B8B8, 0xFF000000, 0xFF000000};

    namespace
    {
        uint8_t reverseSpriteBits(uint8_t value)
        {
            value = static_cast<uint8_t>(((value & 0xF0) >> 4) | ((value & 0x0F) << 4));
            value = static_cast<uint8_t>(((value & 0xCC) >> 2) | ((value & 0x33) << 2));
            return static_cast<uint8_t>(((value & 0xAA) >> 1) | ((value & 0x55) << 1));
        }

        bool isBattletoadsSpriteZeroWait(const Bus *bus)
        {
            if (!bus || !bus->cpu || !bus->cart || bus->cart->getRomHash() != "279710DC" ||
                bus->cpu->a != 0x40)
                return false;

            uint16_t loopAddress;
            if (bus->cpu->pc == 0x8641)
                loopAddress = 0x863E;
            else if (bus->cpu->pc == 0x8631)
                loopAddress = 0x862E;
            else
                return false;

            constexpr uint8_t loopSignature[] = {0x2C, 0x02, 0x20, 0xF0, 0xFB};
            for (size_t offset = 0; offset < sizeof(loopSignature); ++offset)
            {
                uint8_t value = 0;
                if (!bus->cart->cpuRead(loopAddress + offset, value) || value != loopSignature[offset])
                    return false;
            }
            return true;
        }
    }

    static const uint32_t PALETTE_SMOOTH[64] = {
        0xFF6A6A6A, 0xFF001E8C, 0xFF0610A0, 0xFF2A009B, 0xFF4E007A, 0xFF5B0047, 0xFF570012, 0xFF450D00,
        0xFF292200, 0xFF093300, 0xFF003D00, 0xFF003D17, 0xFF003754, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFB5B5B5, 0xFF004ADC, 0xFF2B36FA, 0xFF6320EF, 0xFF9514C3, 0xFFA91681, 0xFFA4253A, 0xFF8F3D00,
        0xFF695600, 0xFF376E00, 0xFF147B00, 0xFF007A41, 0xFF007197, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFFFFFFF, 0xFF3C96FF, 0xFF6C81FF, 0xFFA76BFF, 0xFFDD5DFF, 0xFFF85CD2, 0xFFF66D81, 0xFFE1873A,
        0xFFBAA206, 0xFF87BA00, 0xFF60C823, 0xFF45C874, 0xFF40BFD1, 0xFF454545, 0xFF000000, 0xFF000000,
        0xFFFFFFFF, 0xFFA9D4FF, 0xFFBDCCFF, 0xFFD5C3FF, 0xFFEBBDFF, 0xFFF7BDEE, 0xFFF7C4CE, 0xFFEFCEB1,
        0xFFDED99C, 0xFFC9E39C, 0xFFB9E9AB, 0xFFAEE9CC, 0xFFACE5F2, 0xFFAEAEAE, 0xFF000000, 0xFF000000};

    static const uint32_t PALETTE_NESTOPIA[64] = {
        0xFF7C7C7C, 0xFF0000FC, 0xFF0000BC, 0xFF4428BC, 0xFF940084, 0xFFA80020, 0xFFA81000, 0xFF881400,
        0xFF503000, 0xFF007800, 0xFF006800, 0xFF005800, 0xFF004058, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFBCBCBC, 0xFF0078F8, 0xFF0058F8, 0xFF6844FC, 0xFFD800CC, 0xFFE40058, 0xFFF83800, 0xFFE45C10,
        0xFFAC7C00, 0xFF00B800, 0xFF00A800, 0xFF00A844, 0xFF008888, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFF878F8, 0xFF3CBCFC, 0xFF68A0FC, 0xFFB488FC, 0xFFF878F8, 0xFFFD78B4, 0xFFF88444, 0xFFF89800,
        0xFFE4D410, 0xFF58D854, 0xFF58F898, 0xFF00E8D8, 0xFF787878, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFFCFCFC, 0xFFA4E4FC, 0xFFB8B8F8, 0xFFD8B8F8, 0xFFF8B8F8, 0xFFF8A4C0, 0xFFF0D0B0, 0xFFFCE0A8,
        0xFFF8D878, 0xFFD8F878, 0xFFB8F8B8, 0xFFB8F8D8, 0xFF00FCFC, 0xFFF8D8F8, 0xFF000000, 0xFF000000};

    static const uint32_t PALETTE_WAVEBEAM[64] = {
        0xFF525252, 0xFF00009C, 0xFF0000B5, 0xFF3100A5, 0xFF6B007B, 0xFF8B0039, 0xFF830000, 0xFF5A0C00,
        0xFF292200, 0xFF003500, 0xFF003D00, 0xFF003518, 0xFF002A52, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFF9C9C9C, 0xFF0042F7, 0xFF0021F7, 0xFF5A00F7, 0xFFA500D6, 0xFFD60073, 0xFFCE1000, 0xFF9C3100,
        0xFF5A4A00, 0xFF006300, 0xFF007300, 0xFF006B42, 0xFF005A9C, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFECEEEC, 0xFF319CF7, 0xFF527BF7, 0xFF9C5AF7, 0xFFED42F7, 0xFFF731BD, 0xFFF74A5A, 0xFFDE6B00,
        0xFF9C8B00, 0xFF31A500, 0xFF00B521, 0xFF00AD73, 0xFF009CDE, 0xFF313131, 0xFF000000, 0xFF000000,
        0xFFECEEEC, 0xFFADDEF7, 0xFFBDCEF7, 0xFFD6BDF7, 0xFFF7BDF7, 0xFFF7BDDE, 0xFFF7C6BD, 0xFFF7CE9C,
        0xFFDEDE9C, 0xFFBDE79C, 0xFF9CEFBD, 0xFF9CEEDE, 0xFF9CE7F7, 0xFFBDBDBD, 0xFF000000, 0xFF000000};

    static const uint32_t PALETTE_CYBER_NEON[64] = {
        0xFF6A6A6A, 0xFF8C1E00, 0xFF0610A0, 0xFF9B002A, 0xFF7A004E, 0xFF47005B, 0xFF120057, 0xFF000D45,
        0xFF002229, 0xFF003309, 0xFF003D00, 0xFF173D00, 0xFF543700, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFB5B5B5, 0xFFDC4A00, 0xFF2B36FA, 0xFFEF2063, 0xFFC31495, 0xFF8116A9, 0xFF3B25A4, 0xFF003D8F,
        0xFF005669, 0xFF006E37, 0xFF007B14, 0xFF417A00, 0xFF977100, 0xFF000000, 0xFF000000, 0xFF000000,
        0xFFFFFFFF, 0xFFFF963C, 0xFF6C81FF, 0xFFFF6BA7, 0xFFFF5DDD, 0xFFD25CF8, 0xFF816DF6, 0xFF3A87E1,
        0xFF06A2BA, 0xFF00BA87, 0xFF23C860, 0xFF74C845, 0xD1BF40FF, 0xFF454545, 0xFF000000, 0xFF000000,
        0xFFFFFFFF, 0xFFD4A9FF, 0xFFBDCCFF, 0xFFC3D5FF, 0xFFBDEBFF, 0xFFBDF7EE, 0xFFC4F7CE, 0xCEEFB1FF,
        0xFF9CD9DE, 0xFF9CE3C9, 0xABE9B9FF, 0xCCE9AEFF, 0xF2E5ACFF, 0xFFAEAEAE, 0xFF000000, 0xFF000000};

    // Aproximação RGB para as paletas artísticas. Cada bit de ênfase atenua
    // os outros dois canais em 25%. A CPU e o shader usam a mesma tabela.
    const VideoDot::ColorTable VideoDot::colors = []
    {
        const uint32_t *const presets[] = {
            nesSystemPalette, PALETTE_SMOOTH, PALETTE_NESTOPIA, PALETTE_WAVEBEAM, PALETTE_CYBER_NEON};
        ColorTable table{};
        for (unsigned bank = 0; bank < BankCount; ++bank)
        {
            const unsigned emphasis = bank / PaletteCount;
            for (unsigned i = 0; i < 64; ++i)
            {
                const uint32_t color = presets[bank % PaletteCount][i];
                auto channel = [=](unsigned shift, unsigned bit)
                {
                    unsigned value = (color >> shift) & 255;
                    for (unsigned flag : {1u, 2u, 4u})
                        if (flag != bit && (emphasis & flag))
                            value = (value * 3 + 2) / 4;
                    return value << shift;
                };
                table[bank * 64 + i] = (color & 0xff000000u) | channel(16, 1) | channel(8, 2) | channel(0, 4);
            }
        }
        return table;
    }();
    static unsigned paletteBank = 0;

    PPU::PPU()
    {
        std::fill(paletteTable.begin(), paletteTable.end(), 0x00);
        std::fill(frameBuffer.begin(), frameBuffer.end(), 0xFF000000); // Inicializa com preto opaco
        std::fill(oamMemory.begin(), oamMemory.end(), 0xFF);           // Inicializa fora da tela (Y=255)
        secondaryOam.fill(0xFF);

        // Debug: Inicializa paletas com valores padrão para o Viewer funcionar sem ROM carregar paletas
        vramAddr = 0;
        tempAddr = 0;
        fineX = 0;

        scanline = -1;
        cycle = 0;
        sprite0HitPending = false;
    }

    PPU::~PPU()
    {
    }

    const VsSystem *PPU::vsSystem() const
    {
        return bus && bus->cart ? bus->cart->vsSystem() : nullptr;
    }

    const uint32_t *PPU::activePalette() const
    {
        const auto *vs = vsSystem();
        return vs ? vs->palette(ppuMask >> 5) : getSystemPalette();
    }

    const uint32_t *PPU::getSystemPalette()
    {
        return VideoDot::colors.data() + paletteBank * 64;
    }

    void PPU::setSystemPalette(PaletteType type)
    {
        const auto index = static_cast<unsigned>(type);
        paletteBank = index < VideoDot::PaletteCount ? index : 0u;
    }

    bool PPU::zapperConnected() const
    {
        return bus && bus->joysticks && bus->joysticks->port2Device == IO::DeviceType::Zapper;
    }

    bool PPU::getZapperLightSense() const
    {
        return cycle < zapperLightUntil && zapperConnected();
    }

    void PPU::setZapperPos(int x, int y)
    {
        if (x < 0 || x >= 256 || y < 0 || y >= 240 || !zapperConnected())
            x = y = -1;
        if (x == zapperX && y == zapperY)
            return;
        zapperX = x;
        zapperY = y;
        prepareZapperLine(0);
    }

    void PPU::prepareZapperLine(int elapsedDots)
    {
        zapperNextDot = 0; // Nenhum pixel visível usa o dot 0.
        zapperCharge = 0;
        if (zapperX < 0 || !zapperConnected())
        {
            zapperLightUntil = 0;
            return;
        }
        // A luz também decai no VBlank e durante o pré-render curto do NTSC.
        zapperLightUntil = std::max(0, zapperLightUntil - elapsedDots);
        if (scanline >= 0 && scanline < 240 && std::abs(scanline - zapperY) <= 2)
        {
            // O pixel X aparece no dot X + 1. A mira pode mudar no meio da linha.
            const int first = std::max(1, zapperX - 1);
            zapperLastDot = std::min(256, zapperX + 3);
            if (cycle <= zapperLastDot)
                zapperNextDot = std::max<int>(cycle, first);
        }
    }

    void PPU::sampleZapper(unsigned color)
    {
        zapperNextDot = cycle < zapperLastDot ? cycle + 1 : 0;
        // Índice já mascarado pela PPU. Usa a paleta de referência com a
        // ênfase do dot, independentemente da paleta escolhida pelo usuário.
        const uint32_t rgb = vsSystem() ? activePalette()[color] : VideoDot::colors[emphasisBank * 64 + color];
        const int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
        const int luma = (299 * r + 587 * g + 114 * b + 500) / 1000;
        if (!luma)
            return;
        zapperCharge += luma;
        const int width = zapperLastDot - std::max(1, zapperX - 1) + 1;
        // Aproximação da resposta do sensor às faixas de cinza $00, $10 e
        // $20/$30 medidas com Zap Ruder (https://www.nesdev.org/wiki/Zapper).
        const int lines = zapperCharge >= 220 * width ? 26 : zapperCharge >= 140 * width ? 24
                                                         : zapperCharge >= 75 * width    ? 19
                                                                                         : 0;
        if (lines)
            zapperLightUntil = std::max(zapperLightUntil, cycle + 1 + lines * 341);
    }

    void PPU::updateColorMask()
    {
        colorMask = (ppuMask & 1) ? 0x30 : 0x3f;
        unsigned emphasis = ppuMask >> 5;
        if (pal) // A PPU PAL troca os bits de vermelho e verde.
            emphasis = (emphasis & 4) | ((emphasis & 1) << 1) | ((emphasis & 2) >> 1);
        emphasisBank = emphasis * VideoDot::PaletteCount;
        refreshRenderPalette();
    }

    void PPU::refreshRenderPalette()
    {
        // Apenas a composição trata o pixel zero de cada paleta como backdrop.
        // PPUDATA e forced blank continuam lendo a entrada original.
        for (size_t i = 0; i < renderPalette.size(); ++i)
            renderPalette[i] = paletteTable[i] & colorMask;
        renderPalette[4] = renderPalette[8] = renderPalette[12] = renderPalette[0];
    }

    const uint32_t *PPU::getFrameBuffer() const
    {
        if (!raster.empty())
            std::transform(raster.begin(), raster.end(), frameBuffer.begin(), VideoDot::resolve);
        return frameBuffer.data();
    }

    const uint32_t *PPU::videoOutput(bool layers)
    {
        if (layers)
        {
            if (raster.empty())
                raster.assign(frameBuffer.begin(), frameBuffer.end());
            return raster.data();
        }
        if (!raster.empty())
        {
            getFrameBuffer();
            raster.clear();
        }
        return frameBuffer.data();
    }

    uint16_t PPU::spritePatternAddress(const SpriteFetchUnit &sprite, int row) const
    {
        const int spriteHeight = (ppuCtrl & 0x20) ? 16 : 8;
        row &= spriteHeight - 1;
        if (sprite.attributes & 0x80)
            row = spriteHeight - 1 - row;
        if (spriteHeight == 16)
        {
            const uint16_t table = (sprite.tile & 1) ? 0x1000 : 0;
            const uint8_t tile = (sprite.tile & 0xFE) + (row >> 3);
            return table + (uint16_t(tile) << 4) + (row & 7);
        }
        return ((ppuCtrl & 8) ? 0x1000 : 0) + (uint16_t(sprite.tile) << 4) + row;
    }

    // Os oito slots do hardware já foram buscados na linha anterior. Só a
    // composição usa as entradas restantes, sem modificar OAM2, /RD ou A12.
    void PPU::prepareExtraSprites()
    {
        if (!bus || scanline <= 0 || scanline >= 240 || scanlineSpriteCount != 8)
            return;

        auto &sprites = currentBank();
        const int height = (ppuCtrl & 0x20) ? 16 : 8;
        for (int i = sprites[7].oamIndex + 1; i < 64 && scanlineSpriteCount < 64; ++i)
        {
            const uint8_t *oam = oamMemory.data() + i * 4;
            const int row = scanline - oam[0] - 1;
            if (row < 0 || row >= height)
                continue;

            auto &sprite = sprites[scanlineSpriteCount++];
            sprite = SpriteFetchUnit{};
            sprite.oamIndex = static_cast<uint8_t>(i);
            sprite.y = oam[0];
            sprite.tile = oam[1];
            sprite.attributes = oam[2];
            sprite.x = oam[3];
            sprite.row = static_cast<uint8_t>(row);
            sprite.patternAddress = spritePatternAddress(sprite, row);
            bus->ppuPeek(sprite.patternAddress, sprite.patternLow, PpuReadContext::Sprite);
            bus->ppuPeek(sprite.patternAddress + 8, sprite.patternHigh, PpuReadContext::Sprite);
        }
        if (scanlineSpriteCount > 8)
            indexExtraSprites();
    }

    // Reconstruído também ao restaurar um snapshot, sem consultar o cartucho.
    void PPU::indexExtraSprites()
    {
        extraSpritePixels.fill(0);
        const auto &sprites = currentBank();
        for (int i = 8; i < scanlineSpriteCount; ++i)
        {
            const auto &sprite = sprites[i];
            const uint8_t flags = (sprite.attributes & 0x20) | ((sprite.attributes & 3) << 2);
            for (int col = 0; col < 8 && sprite.x + col < 256; ++col)
            {
                auto &pixel = extraSpritePixels[sprite.x + col];
                if (pixel)
                    continue;
                const int bit = (sprite.attributes & 0x40) ? col : 7 - col;
                const uint8_t color = ((sprite.patternLow >> bit) & 1) | (((sprite.patternHigh >> bit) & 1) << 1);
                if (color)
                    pixel = flags | color;
            }
        }
    }

    // Os oito shifters reais avançam mesmo se um sprite anterior cobrir o pixel.
    uint8_t PPU::shiftSprites(bool earlyPixel)
    {
        auto &sprites = currentBank();
        uint8_t pixel = 0;
        nextSpriteX = 256;
        for (int i = 0; i < std::min(scanlineSpriteCount, 8); ++i)
        {
            auto &sprite = sprites[i];
            if (!(sprite.patternLow | sprite.patternHigh))
                continue;
            if (sprite.xCounter > spriteXClocks && !earlyPixel)
            {
                nextSpriteX = std::min(nextSpriteX, int(sprite.xCounter));
                continue;
            }
            if (!pixel && sprite.oamIndex < 64)
            {
                const uint8_t color = (sprite.patternLow >> 7) | ((sprite.patternHigh >> 6) & 2);
                if (color)
                {
                    pixel = (sprite.attributes & 0x20) | ((sprite.attributes & 3) << 2) | color;
                    if (sprite.oamIndex == 0)
                        pixel |= SpriteZeroPixel;
                }
            }
            sprite.patternLow <<= 1;
            sprite.patternHigh <<= 1;
            if (sprite.patternLow | sprite.patternHigh)
                nextSpriteX = 0;
        }
        return pixel;
    }

    void PPU::synchronizeSpriteCounters()
    {
        for (int i = 0; i < std::min(scanlineSpriteCount, 8); ++i)
        {
            auto &counter = currentBank()[i].xCounter;
            counter = static_cast<uint8_t>(std::max(0, counter - spriteXClocks));
        }
        spriteXClocks = nextSpriteX = 0;
    }

    void PPU::connectBus(Bus *bus)
    {
        this->bus = bus;
    }

    uint8_t PPU::cpuRead(uint16_t addr, bool readOnly)
    {
        addr &= 0x0007;
        switch (addr)
        {
        case 0x0002: // PPUSTATUS ($2002)
        {
            // Retorna o status (vblank, sprite 0 hit, etc)
            uint8_t data = (ppuStatus & 0xE0) | (ppuIoBusLatch & 0x1F);

            // Fallback temporário de Battletoads: o wait de raster do jogo
            // não recebe o hit pela composição normal dos pixels.
            // const bool mapper7RasterHitHack = !readOnly && scanline == 30 && cycle >= 255 && cycle < 341 &&
            //                                   ppuCtrl == 0x10 && ppuMask == 0x18 &&
            //                                   oamMemory[0] == 0x1C && oamMemory[3] == 0xFE &&
            //                                   isBattletoadsSpriteZeroWait(bus);
            // if ((data & 0x40) == 0 && mapper7RasterHitHack)
            // {
            //     ppuStatus |= 0x40;
            //     data |= 0x40;
            //     static bool loggedHack = false;
            //     if (!loggedHack)
            //     {
            //         std::cerr << "PPU: Battletoads Sprite 0 wait-loop hack enabled" << std::endl;
            //         loggedHack = true;
            //     }
            // }

            // No NES real, apenas o bit de VBlank ($80) é limpo na leitura de $2002.
            // O bit de Sprite 0 Hit ($40) permanece setado até o pré-render scanline.
            if (!readOnly)
            {
                if (scanline == 241 && cycle == 1)
                    suppressVblank = true;
                // PPUSTATUS dirige os bits 7-5; os bits baixos mantêm o valor
                // que já estava no barramento interno da PPU.
                ppuStatus &= ~0x80;
                // Cancela apenas a borda ainda não amostrada pela CPU.
                nmi = false;
                // No NES real, $2005 e $2006 compartilham o mesmo latch de escrita (w)
                addressLatch = 0;
                // VBlank é capturado no início da leitura. Os flags de sprite
                // continuam dirigindo o barramento até o fim de M2.
                if (cpuReadPhaseCallback)
                {
                    cpuReadPhaseCallback(cpuReadPhaseContext);
                    data = static_cast<uint8_t>((data & 0x9F) | (ppuStatus & 0x60));
                }
                const auto *vs = vsSystem();
                if (vs && vs->ppu >= 9 && vs->ppu <= 11)
                    drivePpuIoBus(vs->status(data), 0xFF);
                else
                    drivePpuIoBus(data, 0xE0);
            }
            return vsSystem() ? vsSystem()->status(data) : data;
        }

        case 0x0004: // OAMDATA ($2004)
        {
            if (!readOnly && cpuReadPhaseCallback)
                cpuReadPhaseCallback(cpuReadPhaseContext);
            // Durante a renderização, a CPU observa o barramento interno usado
            // pela limpeza, avaliação e busca dos sprites.
            const bool rendering = isRenderingOamAccess();
            uint8_t data = rendering ? oamDataBusLatch : oamMemory[oamAddr];
            // Os bits 2-4 do byte de atributos não existem na OAM primária.
            if (!rendering && (oamAddr & 3) == 2)
                data &= 0xE3;
            if (!readOnly)
                drivePpuIoBus(data, 0xFF);
            return data;
        }

        case 0x0007: // PPUDATA ($2007)
        {
            const uint16_t addr = vramAddr & 0x3FFF;
            if (readOnly)
            {
                if (addr < 0x3F00)
                    return dataBuffer;

                return static_cast<uint8_t>((readPalette(addr) & colorMask) | (ppuIoBusLatch & 0xC0));
            }

            const bool delayedRenderingRead = !pal && isRenderingActive() && addr < 0x3F00;
            uint8_t data;
            if (addr >= 0x3F00)
            {
                // A paleta é interna ao PPU; só o endereço espelhado da
                // nametable acessa a memória externa e atualiza o A12 do MMC3.
                if (bus)
                    bus->ppuAddressUpdated(addr);
                data = static_cast<uint8_t>((readPalette(addr) & colorMask) | (ppuIoBusLatch & 0xC0));
                dataBuffer = ppuFetch(addr & 0x2FFF, PpuReadContext::Cpu);
            }
            else
            {
                data = dataBuffer;
                if (delayedRenderingRead)
                {
                    // O preenchimento ocorre depois do fim da leitura da CPU,
                    // quando a PPU já pode estar lendo outro endereço.
                    pendingPpuDataReadDots = 6;
                }
                else
                    dataBuffer = ppuFetch(addr, PpuReadContext::Cpu);
            }

            drivePpuIoBus(data, addr >= 0x3F00 ? 0x3F : 0xFF);
            if (!delayedRenderingRead)
                incrementDataAddress();
            return data;
        }
        }
        // PPUCTRL, PPUMASK, OAMADDR, PPUSCROLL e PPUADDR não dirigem dados
        // durante a leitura: a CPU observa o valor retido no barramento da PPU.
        return ppuIoBusLatch;
    }

    void PPU::cpuWrite(uint16_t addr, uint8_t data)
    {
        addr &= 0x0007; // Mapeia o intervalo $2000-$3FFF para os 8 registradores básicos
        const auto *vs = vsSystem();
        if (addr < 2 && vs && vs->ppu >= 8 && vs->ppu <= 12)
            addr ^= 1;
        // Toda escrita na interface da PPU carrega seu barramento interno,
        // inclusive escritas em registradores somente de leitura.
        drivePpuIoBus(data, 0xFF);

        // Durante o reset interno da PPU, estas escritas não alteram os
        // registradores nem o latch compartilhado de $2005/$2006.
        if (resetRegisterWriteLockoutDots > 0 &&
            (addr == 0x0000 || addr == 0x0001 || addr == 0x0005 || addr == 0x0006))
            return;

        switch (addr)
        {
        case 0x0000: // PPUCTRL ($2000)
        {
            uint8_t oldNmiEnabled = ppuCtrl & 0x80;
            ppuCtrl = data;
            tempAddr = (tempAddr & 0xF3FF) | ((static_cast<uint16_t>(data) & 0x03) << 10);
            // Se habilitar NMI durante o VBlank, dispara imediatamente
            if (!oldNmiEnabled && (ppuCtrl & 0x80) && (ppuStatus & 0x80))
                nmi = true;
            // A linha inativa não pode produzir uma NMI na próxima amostragem.
            if (!(ppuCtrl & 0x80))
                nmi = false;
            break;
        }

        case 0x0001: // PPUMASK ($2001)
        {
            ppuMask = data;
            updateColorMask();
            // Os bits 3 e 4 passam pelo atraso de rendering em PPU::clock().
            break;
        }

        case 0x0003: // OAMADDR ($2003)
            oamAddr = data;
            break;

        case 0x0004: // OAMDATA ($2004)
            if (isRenderingActive())
            {
                // Na pré-renderização o circuito de avaliação permanece no
                // modo +4, que também limpa os dois bits baixos. No dot 0 da
                // linha seguinte, a busca anterior ainda deixa esse modo ativo.
                // As demais fases mantêm o modelo anterior de incremento.
                if (scanline == -1 || cycle == 0)
                    oamAddr = static_cast<uint8_t>((oamAddr + 4) & 0xFC);
                else
                    oamAddr = static_cast<uint8_t>((oamAddr & 0x03) | ((oamAddr + 4) & 0xFC));
            }
            else
            {
                oamMemory[oamAddr] = (oamAddr & 3) == 2 ? (data & 0xE3) : data;
                oamDataBusLatch = data;
                oamAddr++;
            }
            break;

        case 0x0005: // PPUSCROLL ($2005)
        {
            if (addressLatch == 0)
            {
                // Primeira escrita: Coarse X e Fine X
                fineX = data & 0x07;
                tempAddr = (tempAddr & 0xFFE0) | (data >> 3);
                addressLatch = 1;
            }
            else
            {
                // Segunda escrita: Coarse Y e Fine Y
                tempAddr = (tempAddr & 0x8C1F) | ((static_cast<uint16_t>(data) & 0x07) << 12) | ((static_cast<uint16_t>(data) & 0xF8) << 2);
                addressLatch = 0;
            }
            break;
        }

        case 0x0006: // PPUADDR ($2006)
            // Escrita dupla: primeiro MSB, depois LSB
            if (addressLatch == 0)
            {
                tempAddr = (tempAddr & 0x00FF) | ((static_cast<uint16_t>(data) & 0x3F) << 8);
                addressLatch = 1;
            }
            else
            {
                tempAddr = (tempAddr & 0xFF00) | data;
                addressLatch = 0;
                if (!pal && isRenderingActive())
                {
                    // Neste núcleo, a escrita da CPU inicia no dot corrente;
                    // a cópia t -> v ocorre no quarto clock a partir dele.
                    pendingAddressTransferDots = 4;
                    break;
                }
                pendingAddressTransferDots = 0;
                applyAddressTransfer();
                // Fora do rendering, carregar v também muda os pinos de
                // endereço: o MMC3 pode contar A12 mesmo sem ler CHR.
                if (bus && !isRenderingActive())
                    bus->ppuAddressUpdated(vramAddr & 0x3FFF);
            }
            break;

        case 0x0007: // PPUDATA ($2007)
            ppuWrite(vramAddr & 0x3FFF, data);
            incrementDataAddress();
            break;
        }
    }

    uint8_t PPU::ppuRead(uint16_t addr, PpuReadContext context) const
    {
        uint8_t data = 0x00;
        addr &= 0x3FFF;

        if (bus && bus->ppuRead(addr, data, context))
        {
            return data;
        }

        // Se o Mapper não respondeu e o endereço está no range de Name Tables
        if (addr >= 0x2000 && addr <= 0x3EFF)
        {
            return vram.read(addr, bus ? bus->getMirrorMode() : MirrorMode::HORIZONTAL);
        }

        // Se não for do cartucho, verifica paletas
        if (addr >= 0x3F00 && addr <= 0x3FFF)
        {
            addr &= 0x001F;
            // Espelhamento de paletas: $3F10/$3F14/$3F18/$3F1C -> $3F00/$3F04/$3F08/$3F0C
            // (endereços sprite background) -> (endereços universal background)
            if ((addr & 0x0013) == 0x0010)
                addr &= 0x000F;
            return paletteTable[addr];
        }

        return 0x00;
    }

    uint8_t PPU::ppuFetch(uint16_t addr, PpuReadContext context)
    {
        addr &= 0x3FFF;
        const bool collision = ppuDataReadCollisionThisDot && context != PpuReadContext::Cpu && (cycle & 1);
        if (collision)
            // Aproximação determinística do feedback ALE/READ: usa como byte
            // baixo o dado anterior do barramento. Coincide com pontos fixos
            // estáveis, mas não simula oscilações ou ruído analógico.
            addr = (addr & 0x3F00) | lastRenderingFetchValue;
        if (bus)
            bus->ppuAddressUpdated(addr);
        if (context == PpuReadContext::Cpu)
        {
            if (bus)
                bus->ppuReadOccurred(addr);
        }
        else
            pendingMapperRead = addr;
        const uint8_t value = ppuRead(addr, context);
        if (collision)
            dataBuffer = value;
        if (context != PpuReadContext::Cpu)
            lastRenderingFetchValue = value;
        return value;
    }

    uint8_t PPU::ppuFetchSprite(uint16_t addr)
    {
        addr &= 0x3FFF;
        const bool collision = ppuDataReadCollisionThisDot && (cycle & 1);
        if (collision)
            addr = (addr & 0x3F00) | lastRenderingFetchValue;
        if (bus)
            bus->ppuAddressUpdated(addr);
        pendingMapperRead = addr;
        const uint8_t value = ppuReadSprite(addr);
        if (collision)
            dataBuffer = value;
        lastRenderingFetchValue = value;
        return value;
    }

    uint8_t PPU::readPalette(uint16_t addr) const
    {
        addr &= 0x001F;
        if ((addr & 0x0013) == 0x0010)
            addr &= 0x000F;
        return paletteTable[addr];
    }

    bool PPU::isRenderingOamAccess() const
    {
        return isRenderingActive() && cycle >= 0 && cycle <= 340;
    }

    uint8_t PPU::effectivePpuMask() const
    {
        // PPUMASK é legível imediatamente pelo estado do registrador, mas os
        // bits que ligam background/sprites só afetam o rendering após 3 dots.
        return static_cast<uint8_t>((ppuMask & 0xE7) | effectiveRenderMask);
    }

    void PPU::drivePpuIoBus(uint8_t value, uint8_t drivenBits)
    {
        synchronizePpuIoBusDecay();
        const uint8_t retainedBits = static_cast<uint8_t>(~drivenBits);
        ppuIoBusLatch = static_cast<uint8_t>((ppuIoBusLatch & retainedBits) | (value & drivenBits));

        ppuIoBusDecayNext = 0;
        for (uint8_t bit = 0; bit < 8; ++bit)
        {
            uint32_t &counter = ppuIoBusDecayCounters[bit];
            if (drivenBits & (1u << bit))
                counter = PpuIoBusDecayDots;
            if (counter > 0 && (ppuIoBusDecayNext == 0 || counter < ppuIoBusDecayNext))
                ppuIoBusDecayNext = counter;
        }
    }

    void PPU::clockPpuIoBusDecay()
    {
        if (ppuIoBusDecayNext == 0)
            return;
        ++ppuIoBusDecayElapsed;
        if (--ppuIoBusDecayNext == 0)
            synchronizePpuIoBusDecay();
    }

    void PPU::synchronizePpuIoBusDecay()
    {
        // Materializa os mesmos valores que oito decrementos por dot
        // produziriam, inclusive quando só alguns bits foram recarregados.
        ppuIoBusDecayNext = 0;
        for (uint8_t bit = 0; bit < 8; ++bit)
        {
            uint32_t &counter = ppuIoBusDecayCounters[bit];
            if (counter == 0)
                continue;
            if (counter <= ppuIoBusDecayElapsed)
            {
                counter = 0;
                ppuIoBusLatch &= static_cast<uint8_t>(~(1u << bit));
            }
            else
            {
                counter -= ppuIoBusDecayElapsed;
                if (ppuIoBusDecayNext == 0 || counter < ppuIoBusDecayNext)
                    ppuIoBusDecayNext = counter;
            }
        }
        ppuIoBusDecayElapsed = 0;
    }

    bool PPU::isRenderingActive() const
    {
        const bool renderingScanline = scanline == -1 || (scanline >= 0 && scanline < 240);
        return renderingScanline && (effectivePpuMask() & 0x18) != 0;
    }

    void PPU::incrementDataAddress()
    {
        if (isRenderingActive())
        {
            // Durante a renderização, o acesso a $2007 aciona os dois
            // incrementos do endereço de scroll, independentemente de PPUCTRL.
            uint16_t incrementedAddress = incrementScrollXAddress(vramAddr);
            incrementedAddress = incrementScrollYAddress(incrementedAddress) & 0x7FFF;

            uint8_t conflictAxes = 0;
            if (cycle == 257)
                conflictAxes |= ScrollConflictX;
            if (scanline == -1 && cycle >= 280 && cycle <= 304)
                conflictAxes |= ScrollConflictY;

            if (conflictAxes != 0)
            {
                // Em dot 257 há cópia horizontal; no pré-render, dots 280-304
                // repetem a cópia vertical. O acesso a $2007 colide com esses
                // bits e altera tanto v quanto t.
                applyScrollBusConflict(incrementedAddress, conflictAxes, false);
            }
            else
            {
                vramAddr = incrementedAddress;
            }
            return;
        }

        vramAddr = (vramAddr + ((ppuCtrl & 0x04) ? 32 : 1)) & 0x7FFF;
        // A borda pode surgir no incremento, como em $0FFF -> $1000.
        // Notificar apenas o endereço lido/escrito perderia esse clock de IRQ.
        if (bus)
            bus->ppuAddressUpdated(vramAddr & 0x3FFF);
    }

    uint8_t PPU::ppuReadSprite(uint16_t addr) const
    {
        uint8_t data = 0x00;
        addr &= 0x3FFF;

        if (bus && bus->ppuReadSprite(addr, data))
            return data;

        return ppuRead(addr);
    }

    void PPU::ppuWrite(uint16_t addr, uint8_t data)
    {
        addr &= 0x3FFF;

        if (bus)
            bus->ppuAddressUpdated(addr);

        if (bus && bus->ppuWrite(addr, data))
        {
            return;
        }

        if (addr >= 0x2000 && addr <= 0x3EFF)
        {
            vram.write(addr, data, bus ? bus->getMirrorMode() : MirrorMode::HORIZONTAL);
            return;
        }

        if (addr >= 0x3F00 && addr <= 0x3FFF)
        {
            addr &= 0x001F;
            // No NES, os endereços $3F10, $3F14, $3F18 e $3F1C são espelhos de
            // $3F00, $3F04, $3F08 e $3F0C respectivamente (cores de fundo).
            // Quando escrevemos em $3F00, também escrevemos em $3F10, $3F14, $3F18, $3F1C
            if ((addr & 0x0013) == 0x0010)
                addr &= 0x000F;
            paletteTable[addr] = data;
            refreshRenderPalette();
        }
    }

    std::vector<uint32_t> PPU::getPatternTablePixels(uint8_t patternTableIndex, uint8_t paletteIndex) const
    {
        // Uma Pattern Table tem 16x16 tiles. Cada tile tem 8x8 pixels.
        // Total: 128x128 pixels.
        std::vector<uint32_t> pixels(128 * 128);

        for (uint16_t tileY = 0; tileY < 16; tileY++)
        {
            for (uint16_t tileX = 0; tileX < 16; tileX++)
            {
                // Endereço base do tile: (índice da table * 4096) + (índice do tile * 16 bytes por tile)
                uint16_t offset = (patternTableIndex * 4096) + (tileY * 16 + tileX) * 16;

                for (uint16_t row = 0; row < 8; row++)
                {
                    // Cada linha do tile é composta por 2 bytes (2 planes)
                    uint8_t tileLSB = 0;
                    uint8_t tileMSB = 0;

                    if (bus)
                    {
                        bus->ppuPeek(offset + row, tileLSB);
                        bus->ppuPeek(offset + row + 8, tileMSB);
                    }

                    for (uint16_t col = 0; col < 8; col++)
                    {
                        // O bit 7 é o pixel mais à esquerda.
                        // Combinamos o bit do plane 0 (LSB) e plane 1 (MSB) para ter o índice da cor (0-3)
                        uint8_t pixelColorValue = ((tileLSB >> (7 - col)) & 0x01) | (((tileMSB >> (7 - col)) & 0x01) << 1);

                        // Resolve a cor final usando a paleta selecionada
                        // Endereço na Palette RAM: $3F00 + (paletteIndex * 4) + pixelColorValue
                        uint16_t paletteAddr = 0x3F00 + (paletteIndex * 4) + pixelColorValue;
                        uint8_t systemPaletteIndex = readPalette(paletteAddr) & 0x3F;

                        // Escreve no buffer de pixels na posição correta da imagem 128x128
                        uint32_t pixelX = tileX * 8 + col;
                        uint32_t pixelY = tileY * 8 + row;
                        pixels[pixelY * 128 + pixelX] = activePalette()[systemPaletteIndex];
                    }
                }
            }
        }

        return pixels;
    }

    uint16_t PPU::incrementScrollXAddress(uint16_t address)
    {
        if ((address & 0x001F) == 31)
        {
            address &= ~0x001F;
            address ^= 0x0400;
        }
        else
        {
            address++;
        }
        return address;
    }

    uint16_t PPU::incrementScrollYAddress(uint16_t address)
    {
        if ((address & 0x7000) != 0x7000)
        {
            address += 0x1000;
        }
        else
        {
            address &= ~0x7000;
            uint16_t y = (address & 0x03E0) >> 5;
            if (y == 29)
            {
                y = 0;
                address ^= 0x0800;
            }
            else if (y == 31)
            {
                y = 0;
            }
            else
            {
                y++;
            }
            address = (address & ~0x03E0) | (y << 5);
        }
        return address;
    }

    void PPU::incrementScrollX()
    {
        vramAddr = incrementScrollXAddress(vramAddr);
    }

    void PPU::incrementScrollY()
    {
        vramAddr = incrementScrollYAddress(vramAddr);
    }

    uint8_t PPU::scrollIncrementAxesAtCurrentDot() const
    {
        if (!isRenderingActive())
            return 0;

        uint8_t axes = 0;
        const bool backgroundFetchDot = (cycle >= 1 && cycle <= 256) || (cycle >= 321 && cycle <= 336);
        if (backgroundFetchDot && cycle % 8 == 0)
            axes |= ScrollConflictX;
        if (cycle == 256)
            axes |= ScrollConflictY;
        return axes;
    }

    void PPU::applyAddressTransfer()
    {
        const uint8_t axes = scrollIncrementAxesAtCurrentDot();
        if (axes == 0)
        {
            vramAddr = tempAddr;
            return;
        }
        uint16_t incrementedAddress = vramAddr;
        if (axes & ScrollConflictX)
            incrementedAddress = incrementScrollXAddress(incrementedAddress);
        if (axes & ScrollConflictY)
            incrementedAddress = incrementScrollYAddress(incrementedAddress);
        applyScrollBusConflict(incrementedAddress, axes, true);
    }

    void PPU::applyScrollBusConflict(uint16_t incrementedAddress, uint8_t axes, bool reloadAddress)
    {
        constexpr uint16_t horizontalMask = 0x041F; // Coarse X e nametable horizontal
        constexpr uint16_t verticalMask = 0x7BE0;   // Fine Y, coarse Y e nametable vertical

        uint16_t conflictMask = 0;
        if (axes & ScrollConflictX)
            conflictMask |= horizontalMask;
        if (axes & ScrollConflictY)
            conflictMask |= verticalMask;

        const uint16_t conflictedBits = incrementedAddress & tempAddr & conflictMask;
        tempAddr = (tempAddr & ~conflictMask) | conflictedBits;
        if (reloadAddress)
            vramAddr = tempAddr;
        else
            vramAddr = (incrementedAddress & ~conflictMask) | conflictedBits;

        vramAddr &= 0x7FFF;
        tempAddr &= 0x7FFF;
        pendingScrollConflictAxes |= axes;
        pendingScrollConflictScanline = scanline;
        pendingScrollConflictCycle = cycle;
    }

    void PPU::transferAddressX()
    {
        vramAddr = (vramAddr & 0xFBE0) | (tempAddr & 0x041F);
    }

    void PPU::transferAddressY()
    {
        vramAddr = (vramAddr & 0x841F) | (tempAddr & 0x7BE0);
    }

    void PPU::loadBackgroundShifters()
    {
        const uint32_t attributes = (bgNextTileAttr & 3u) * 0x44444444u;
        const uint32_t tile = patternPlane[bgNextTileLsb] | (patternPlane[bgNextTileMsb] << 1) | attributes;
        bgShifters = (bgShifters & 0xFFFFFFFF00000000ULL) | tile;
    }

    void PPU::updateShifters()
    {
        // O pipeline de fundo avança também com apenas sprites habilitados.
        // A seleção do pixel visível continua controlada pelo bit de fundo.
        // A entrada serial dos planos de padrão é 0 no baixo e 1 no alto.
        bgShifters = (bgShifters << 4) | 2;
    }

    void PPU::driveRenderingAddress()
    {
        // O endereço é apresentado antes da leitura do dado. Mantém A12
        // nos dots 260/324, independentemente do pipeline que consome CHR.
        if (!bus)
            return;
        if (cycle == 0)
        {
            // Dot ocioso das linhas visíveis: início de um fetch CHR abortado
            // pelo fetch de nametable no dot 1. Interrompe o intervalo baixo
            // de A12 entre linhas quando background usa a tabela $1000.
            // O pré-render começa sem o pipeline da linha anterior.
            if (scanline >= 0)
                bus->ppuAddressUpdated(((ppuCtrl & 0x10) ? 0x1000 : 0) +
                                       (uint16_t(bgNextTileId) << 4) + ((vramAddr >> 12) & 7));
            return;
        }
        uint16_t address = 0x2000 | (vramAddr & 0x0FFF);
        if ((cycle >= 0 && cycle < 256) || (cycle >= 320 && cycle < 336))
        {
            const unsigned phase = cycle & 7;
            if (phase == 2)
                address = 0x23C0 | (vramAddr & 0x0C00) | ((vramAddr >> 4) & 0x38) | ((vramAddr >> 2) & 7);
            else if (phase == 4 || phase == 6)
                address = ((ppuCtrl & 0x10) ? 0x1000 : 0) + (uint16_t(bgNextTileId) << 4) +
                          ((vramAddr >> 12) & 7) + (phase == 6 ? 8 : 0);
        }
        else if (cycle >= 256 && cycle < 320)
        {
            const unsigned phase = (cycle - 256) & 7;
            if (phase == 4 || phase == 6)
            {
                const auto &sprite = nextBank()[(cycle - 256) / 8];
                const int height = (ppuCtrl & 0x20) ? 16 : 8;
                const int row = (sprite.attributes & 0x80) ? height - 1 - sprite.row : sprite.row;
                if (height == 16)
                    address = ((sprite.tile & 1) ? 0x1000 : 0) +
                              (uint16_t((sprite.tile & 0xFE) + (row >> 3)) << 4) + (row & 7);
                else
                    address = ((ppuCtrl & 8) ? 0x1000 : 0) + (uint16_t(sprite.tile) << 4) + row;
                if (phase == 6)
                    address += 8;
            }
        }
        else if (cycle != 336 && cycle != 338)
            return;
        bus->ppuAddressUpdated(address & 0x3FFF);
    }

    void PPU::clock()
    {
        if (pendingPpuDataReadDots && --pendingPpuDataReadDots == 0)
        {
            dataBuffer = lastRenderingFetchValue;
            incrementDataAddress();
            ppuDataReadCollisionThisDot = isRenderingActive();
        }
        if (pendingAddressTransferDots && --pendingAddressTransferDots == 0)
        {
            applyAddressTransfer();
            const bool backgroundTileRead = ((cycle >= 2 && cycle <= 256) ||
                                             (cycle >= 322 && cycle <= 336)) &&
                                            (cycle & 7) == 2;
            if (pendingMapperRead != 0xFFFF && backgroundTileRead)
            {
                // ALE capturou o byte baixo no dot anterior; o byte alto
                // segue v durante o dot de leitura da nametable.
                const uint16_t hybridAddress = 0x2000 | (vramAddr & 0x0F00) | (pendingMapperRead & 0xFF);
                if (hybridAddress != pendingMapperRead)
                {
                    pendingMapperRead = hybridAddress;
                    if (bus)
                        bus->ppuAddressUpdated(hybridAddress);
                    bgNextTileId = ppuRead(hybridAddress, PpuReadContext::BackgroundTile);
                }
            }
            if (bus && !isRenderingActive())
                bus->ppuAddressUpdated(vramAddr & 0x3FFF);
        }
        if (pendingMapperRead != 0xFFFF)
        {
            if (bus)
                bus->ppuReadOccurred(pendingMapperRead);
            pendingMapperRead = 0xFFFF;
        }
        clockPpuIoBusDecay();

        if (resetRegisterWriteLockoutDots > 0)
            --resetRegisterWriteLockoutDots;

        // Amostra PPUMASK e atrasa seus bits de rendering por três dots. O
        // quarto estágio mantém o valor anterior nos três dots completos que
        // seguem a escrita, inclusive quando o jogo alterna a máscara perto
        // do incremento vertical no dot 256.
        const bool wasRendering = (effectiveRenderMask & 0x18) != 0;
        renderMaskDelay = (renderMaskDelay << 8) | (ppuMask & 0x18);
        effectiveRenderMask = static_cast<uint8_t>(renderMaskDelay >> 24);
        const bool renderingEnabled = (effectiveRenderMask & 0x18) != 0;
        if (wasRendering && !renderingEnabled && !pal &&
            scanline >= 0 && scanline < 240 && cycle >= 1 && cycle <= 64)
        {
            pendingOamCorruptionRow = secondaryOamClearAddress;
        }
        if (pendingOamCorruptionRow != 0xFF && renderingEnabled && !pal)
        {
            const bool oam2Selected = scanline == -1 ||
                                      (scanline >= 0 && scanline < 240 &&
                                       ((cycle >= 1 && cycle <= 256 && (cycle & 1) == 0) || cycle >= 257));
            if (oam2Selected)
            {
                // A troca de OAM1ADDR para OAM2ADDR pode copiar a linha de oito
                // bytes selecionada por OAMADDR para a linha da OAM secundária.
                for (int i = 0; i < 8; ++i)
                    oamMemory[pendingOamCorruptionRow * 8 + i] = oamMemory[(oamAddr & 0xF8) + i];
                secondaryOam[pendingOamCorruptionRow] = secondaryOam[oamAddr >> 3];
                pendingOamCorruptionRow = 0xFF;
            }
        }
        const uint8_t activeMask = effectivePpuMask();

        // A composição do pixel visível ocorre neste dot, mas o circuito de
        // Sprite 0 Hit expõe o resultado um dot depois (dot 2 é o primeiro
        // em que o flag pode ser observado). Mantemos esse atraso explícito.
        if (sprite0HitPending)
        {
            ppuStatus |= 0x40;
            sprite0HitPending = false;
        }
        // O resultado da avaliação do nono sprite aparece no status um dot
        // depois da comparação, como acontece com o resultado do sprite zero.
        if (spriteOverflowPending)
        {
            ppuStatus |= 0x20;
            spriteOverflowPending = false;
        }

        // Lógica de atualização de Scroll baseada em ciclos
        const bool renderingScanline = renderingEnabled && scanline >= -1 && scanline < 240;
        if (renderingScanline && (cycle & 1) == 0)
            driveRenderingAddress();
        uint8_t scrollConflictAxesThisDot = 0;
        if (pendingScrollConflictAxes)
        {
            // O conflito vale apenas no dot registrado pelo acesso.
            if (pendingScrollConflictScanline == scanline && pendingScrollConflictCycle == cycle)
                scrollConflictAxesThisDot = pendingScrollConflictAxes;
            pendingScrollConflictAxes = 0;
        }

        // O VBlank começa no dot 1 da scanline 241. A borda do status e o NMI
        // precisam ocorrer no mesmo ponto do ciclo da PPU.
        if (scanline == 241 && cycle == 1)
        {
            if (!suppressVblank)
                ppuStatus |= 0x80;
            frameComplete = true;

            if (!suppressVblank && (ppuCtrl & 0x80))
                nmi = true;
            suppressVblank = false;
        }

        // Reset de flags de status deve ocorrer independente de renderingEnabled
        if (scanline == -1 && cycle == 1)
        {
            // Limpa flags de VBlank, Sprite 0 Hit e Overflow no início do pre-render
            ppuStatus &= 0x1F; // Limpa os 3 bits superiores (7, 6, 5)
            nmi = false;       // A linha de NMI também termina com o VBlank.
        }

        const uint16_t vramBeforeHorizontalReload = vramAddr;
        if (renderingScanline)
        {
            if (scanline == -1 && cycle == 1)
            {
                bgShifters = 0;
            }

            if ((cycle >= 1 && cycle <= 256) || (cycle >= 321 && cycle <= 336))
            {
                switch ((cycle - 1) & 7)
                {
                case 0:
                    loadBackgroundShifters();
                    // Os dois primeiros tiles já foram preparados no fim da linha anterior.
                    if (bus)
                        bus->ppuBackgroundTile(cycle >= 321 ? scanline + 1 : scanline,
                                               cycle >= 321 ? (cycle - 321) / 8 : (cycle - 1) / 8 + 2);
                    bgNextTileId = ppuFetch(0x2000 | (vramAddr & 0x0FFF), PpuReadContext::BackgroundTile);
                    break;
                case 2:
                    bgNextTileAttr = ppuFetch(0x23C0 | (vramAddr & 0x0C00) | ((vramAddr >> 4) & 0x38) | ((vramAddr >> 2) & 0x07));
                    if (vramAddr & 0x0040)
                        bgNextTileAttr >>= 4;
                    if (vramAddr & 0x0002)
                        bgNextTileAttr >>= 2;
                    bgNextTileAttr &= 0x03;
                    break;
                case 4:
                    bgNextTileLsb = ppuFetch(((ppuCtrl & 0x10) ? 0x1000 : 0x0000) + ((uint16_t)bgNextTileId << 4) + ((vramAddr >> 12) & 0x07));
                    break;
                case 6:
                    bgNextTileMsb = ppuFetch(((ppuCtrl & 0x10) ? 0x1000 : 0x0000) + ((uint16_t)bgNextTileId << 4) + ((vramAddr >> 12) & 0x07) + 8);
                    break;
                case 7:
                    if (!(scrollConflictAxesThisDot & ScrollConflictX))
                        incrementScrollX();
                    break;
                }
            }

            if (cycle == 256)
            {
                if (!(scrollConflictAxesThisDot & ScrollConflictY))
                    incrementScrollY();
            }

            if (cycle == 257)
            {
                loadBackgroundShifters();
                if (!(scrollConflictAxesThisDot & ScrollConflictX))
                    transferAddressX();
            }

            if (cycle == 337 || cycle == 339)
            {
                if (cycle == 337)
                    loadBackgroundShifters();
                bgNextTileId = ppuFetch(0x2000 | (vramAddr & 0x0FFF));
            }

            // O pre-render scanline (-1) prepara o scroll para o próximo frame
            if (scanline == -1 && cycle >= 280 && cycle <= 304)
            {
                if (!(scrollConflictAxesThisDot & ScrollConflictY))
                    transferAddressY();
            }
        }

        // A avaliação da OAM prepara os sprites da próxima scanline. O hardware
        // limpa a OAM secundária nos dots 1-64 e avalia um byte por vez nos
        // dots 65-256, inclusive no modo de sprites ilimitados.
        if (renderingScanline)
        {
            auto &nextSprites = nextBank();
            if (cycle == 66)
            {
                // A identidade do sprite zero é capturada apenas enquanto
                // rendering está ativo; no pré-render ela é limpa.
                const uint8_t firstY = spriteEvaluationLatch;
                spriteZeroOnNextScanline = scanline >= 0 && scanline - firstY >= 0 &&
                                           scanline - firstY < ((ppuCtrl & 0x20) ? 16 : 8);
            }
            // O circuito libera o incremento nesses dots apenas se a
            // renderização estiver ativa; forced blanking preserva a trava.
            if (cycle == 63 || cycle == 255 || cycle == 339)
                secondaryOamIncrementFrozen = false;
            if (scanline >= 0 && cycle == 1)
            {
                // Só as oito unidades físicas participam da avaliação. Limpe a
                // extensão apenas se o banco foi usado por sprites extras.
                std::fill_n(nextSprites.begin(), 8, SpriteFetchUnit{});
                if (nextSprites[8].oamIndex != 0xff)
                    std::fill(nextSprites.begin() + 8, nextSprites.end(), SpriteFetchUnit{});
                nextScanlineSpriteCount = 0;
                spriteEvaluationIndex = 0;
                spriteEvaluationStartIndex = 0;
                spriteEvaluationByteIndex = 0;
                spriteEvaluationBytesCopied = 0;
                spriteEvaluationLatch = 0xFF;
                oamDataBusLatch = 0xFF;
                secondaryOamAddress = 0;
                secondaryOamClearAddress = 0;
                spriteEvaluationComplete = false;
            }

            if (scanline >= 0 && cycle == 65)
            {
                // A avaliação começa no endereço OAMADDR observado neste dot.
                // Com um endereço desalinhado, o byte apontado é tratado como
                // Y e os bytes seguintes são agrupados como uma entrada de OAM.
                spriteEvaluationIndex = static_cast<uint8_t>(oamAddr >> 2);
                spriteEvaluationStartIndex = spriteEvaluationIndex;
                spriteEvaluationByteIndex = static_cast<uint8_t>(oamAddr & 0x03);
                spriteEvaluationBytesCopied = 0;
            }

            if (scanline >= 0 && cycle >= 1 && cycle <= 64)
            {
                oamDataBusLatch = 0xFF;
                if (cycle >= 2 && (cycle % 2) == 0)
                {
                    secondaryOam[(cycle / 2) - 1] = 0xFF;
                    secondaryOamClearAddress = (secondaryOamClearAddress + 1) & 0x1F;
                }
            }
            else if (scanline >= 0 && cycle >= 65 && cycle <= 256)
            {
                const int targetScanline = scanline + 1;
                const int spriteHeight = (ppuCtrl & 0x20) ? 16 : 8;

                if ((cycle & 1) != 0)
                {
                    // Odd dots read primary OAM at OAM[n][m].
                    if (spriteEvaluationIndex < 64 || spriteEvaluationComplete)
                    {
                        const size_t oamIndex = static_cast<size_t>(spriteEvaluationIndex & 63) * 4 +
                                                spriteEvaluationByteIndex;
                        spriteEvaluationLatch = oamMemory[oamIndex];
                        // Na transição para a busca concluída, a leitura da
                        // OAM2 ainda dirige o barramento antes de m realinhar.
                        oamDataBusLatch = spriteEvaluationComplete && spriteEvaluationByteIndex != 0
                                              ? secondaryOam[secondaryOamAddress & 0x1F]
                                              : spriteEvaluationLatch;
                    }
                    else
                    {
                        spriteEvaluationLatch = 0xFF;
                        oamDataBusLatch = spriteEvaluationLatch;
                    }
                }
                else
                {
                    oamDataBusLatch = spriteEvaluationComplete
                                          ? secondaryOam[secondaryOamAddress & 0x1F]
                                      : static_cast<size_t>(secondaryOamAddress) < secondaryOam.size()
                                          ? spriteEvaluationLatch
                                          : secondaryOam[0];

                    // Após o wrap, a PPU continua a percorrer a OAM primária,
                    // intercalando leituras do endereço parado da OAM2.
                    if (spriteEvaluationComplete)
                    {
                        spriteEvaluationIndex = (spriteEvaluationIndex + 1) & 63;
                        spriteEvaluationByteIndex = 0;
                    }

                    if (!spriteEvaluationComplete)
                    {
                        const int row = targetScanline - (static_cast<int>(spriteEvaluationLatch) + 1);

                        if (static_cast<size_t>(secondaryOamAddress) < secondaryOam.size())
                        {
                            if (spriteEvaluationBytesCopied == 0)
                            {
                                // O Y candidato é escrito antes da comparação.
                                // Se estiver fora de faixa, o endereço não avança
                                // e o próximo candidato sobrescreve esse byte.
                                secondaryOam[secondaryOamAddress] = spriteEvaluationLatch;
                                if (row >= 0 && row < spriteHeight)
                                {
                                    SpriteFetchUnit &sprite = nextSprites[secondaryOamAddress / 4];
                                    // O endereço inicial de avaliação define a
                                    // identidade lógica do sprite 0. Se essa
                                    // entrada não estiver em faixa, a próxima
                                    // não assume essa identidade.
                                    sprite.oamIndex = spriteEvaluationIndex == spriteEvaluationStartIndex
                                                          ? uint8_t{0}
                                                          : spriteEvaluationIndex;
                                    sprite.y = spriteEvaluationLatch;
                                    sprite.row = static_cast<uint8_t>(row);
                                    ++secondaryOamAddress;
                                    if (secondaryOamAddress == 32)
                                        secondaryOamIncrementFrozen = true;
                                    spriteEvaluationBytesCopied = 1;
                                    spriteEvaluationByteIndex = (spriteEvaluationByteIndex + 1) & 0x03;
                                    if (spriteEvaluationByteIndex == 0)
                                        ++spriteEvaluationIndex;
                                }
                                else
                                {
                                    // Um candidato Y fora da faixa avança n e
                                    // realinha m, mesmo se OAMADDR era ímpar.
                                    ++spriteEvaluationIndex;
                                    spriteEvaluationByteIndex = 0;
                                    if (spriteEvaluationIndex >= 64)
                                        spriteEvaluationComplete = true;
                                }
                            }
                            else
                            {
                                secondaryOam[secondaryOamAddress] = spriteEvaluationLatch;
                                SpriteFetchUnit &sprite = nextSprites[secondaryOamAddress / 4];
                                switch (spriteEvaluationBytesCopied)
                                {
                                case 1:
                                    sprite.tile = spriteEvaluationLatch;
                                    break;
                                case 2:
                                    sprite.attributes = spriteEvaluationLatch;
                                    break;
                                case 3:
                                    sprite.x = spriteEvaluationLatch;
                                    break;
                                }

                                ++secondaryOamAddress;
                                if (secondaryOamAddress == 32)
                                    secondaryOamIncrementFrozen = true;
                                ++spriteEvaluationBytesCopied;
                                spriteEvaluationByteIndex = (spriteEvaluationByteIndex + 1) & 0x03;
                                if (spriteEvaluationByteIndex == 0)
                                    ++spriteEvaluationIndex;
                                // O último byte também passa pelo comparador de
                                // faixa: se X estiver fora, m é realinhado após
                                // o incremento, inclusive ao preencher a OAM2.
                                if (spriteEvaluationBytesCopied == 4 && (row < 0 || row >= spriteHeight))
                                    spriteEvaluationByteIndex = 0;

                                if (spriteEvaluationBytesCopied == 4)
                                {
                                    if (nextScanlineSpriteCount < static_cast<int>(nextSprites.size()))
                                        ++nextScanlineSpriteCount;
                                    spriteEvaluationBytesCopied = 0;
                                    if (spriteEvaluationIndex >= 64)
                                        spriteEvaluationComplete = true;
                                }
                            }
                        }
                        else
                        {
                            // Após oito sprites, um Y fora de faixa avança n e
                            // m em diagonal. Ao encontrar um em faixa, lê mais
                            // três bytes antes de terminar a busca de overflow.
                            if (spriteEvaluationBytesCopied != 0 || (row >= 0 && row < spriteHeight))
                            {
                                if (spriteEvaluationBytesCopied == 0)
                                {
                                    spriteOverflowPending = true;
                                    spriteEvaluationBytesCopied = 1;
                                }
                                else if (++spriteEvaluationBytesCopied == 4)
                                {
                                    spriteEvaluationBytesCopied = 0;
                                    spriteEvaluationComplete = true;
                                }
                                ++spriteEvaluationByteIndex;
                                if (spriteEvaluationByteIndex == 4)
                                {
                                    spriteEvaluationByteIndex = 0;
                                    ++spriteEvaluationIndex;
                                }
                            }
                            else
                            {
                                ++spriteEvaluationIndex;
                                spriteEvaluationByteIndex = (spriteEvaluationByteIndex + 1) & 0x03;
                            }

                            if (spriteEvaluationIndex >= 64)
                                spriteEvaluationComplete = true;
                        }
                    }
                }
            }
            else if (cycle >= 257 && cycle <= 320)
            {
                // Os primeiros acessos são buscas fictícias; só os acessos
                // seguintes podem substituir os dados dos shifters.
                if (((cycle - 257) % 8) >= 4)
                    spriteFetchOccurred = true;
                // Durante a busca dos sprites, a PPU força OAMADDR a zero.
                oamAddr = 0;

                const int slot = (cycle - 257) / 8;
                const int phase = (cycle - 257) % 8;
                // Os quatro bytes de cada slot avançam o endereço apenas
                // enquanto rendering está ativo. Uma interrupção da busca
                // deixa esse endereço desalinhado para as leituras seguintes.
                if (cycle == 257 && !secondaryOamIncrementFrozen)
                    secondaryOamAddress = 0;
                if (phase < 4)
                {
                    oamDataBusLatch = secondaryOam[secondaryOamAddress & 0x1F];
                    // A busca consome a OAM secundária no endereço real,
                    // inclusive quando este ficou parado ou desalinhado.
                    SpriteFetchUnit &sprite = nextSprites[slot];
                    switch (phase)
                    {
                    case 0:
                        sprite.y = oamDataBusLatch;
                        sprite.row = static_cast<uint8_t>(scanline - sprite.y);
                        break;
                    case 1:
                        sprite.tile = oamDataBusLatch;
                        break;
                    case 2:
                        sprite.attributes = oamDataBusLatch;
                        break;
                    case 3:
                        sprite.x = oamDataBusLatch;
                        break;
                    }
                    if (!secondaryOamIncrementFrozen)
                    {
                        secondaryOamAddress = (secondaryOamAddress + 1) & 0x1F;
                        if (secondaryOamAddress == 0)
                            secondaryOamIncrementFrozen = true;
                    }
                }

                if (phase == 0 || phase == 2)
                    // O primeiro fetch fictício ainda usa v anterior à cópia
                    // horizontal do dot 257; o segundo usa o novo valor.
                    ppuFetch(0x2000 | ((cycle == 257 ? vramBeforeHorizontalReload : vramAddr) & 0x0FFF), PpuReadContext::Sprite);
                else if (phase == 4)
                {
                    SpriteFetchUnit &sprite = nextSprites[slot];
                    if (!pal && scanline == -1)
                    {
                        // Na ausência de avaliação, a busca usa a OAM2
                        // preservada e o latch anterior de sprite zero.
                        sprite.oamIndex = (slot == 0 && spriteZeroOnNextScanline) ? 0 : static_cast<uint8_t>(slot + 1);
                        nextScanlineSpriteCount = std::max(nextScanlineSpriteCount, slot + 1);
                    }
                    // Uma busca após várias linhas em branco pode reutilizar
                    // a identidade que permaneceu na unidade de sprite.
                    if (secondaryOamIncrementFrozen &&
                        sprite.oamIndex < 64 && nextScanlineSpriteCount <= slot)
                        nextScanlineSpriteCount = slot + 1;
                    const int spriteHeight = (ppuCtrl & 0x20) ? 16 : 8;
                    // O tamanho pode mudar depois da avaliação; na busca,
                    // apenas os bits de linha correspondentes ao tamanho atual
                    // entram no endereço do padrão.
                    // No pré-render NTSC, o comparador vê 261 & 255 = 5.
                    const int evalRow = scanline >= 0 ? scanline - sprite.y : !pal ? 5 - sprite.y
                                                                                   : sprite.row;
                    sprite.patternAddress = spritePatternAddress(sprite, evalRow);
                    sprite.patternLow = ppuFetchSprite(sprite.patternAddress);
                    if (!pal && scanline == -1 && (evalRow < 0 || evalRow >= spriteHeight))
                        sprite.patternLow = 0;
                }
                else if (phase == 6)
                {
                    nextSprites[slot].xCounter = nextSprites[slot].x;
                    nextSprites[slot].patternHigh = ppuFetchSprite(nextSprites[slot].patternAddress + 8);
                    if (!pal && scanline == -1 && (5 - nextSprites[slot].y < 0 || 5 - nextSprites[slot].y >= ((ppuCtrl & 0x20) ? 16 : 8)))
                        nextSprites[slot].patternHigh = 0;
                    if (nextSprites[slot].attributes & 0x40)
                    {
                        nextSprites[slot].patternLow = reverseSpriteBits(nextSprites[slot].patternLow);
                        nextSprites[slot].patternHigh = reverseSpriteBits(nextSprites[slot].patternHigh);
                    }
                }
            }
            else if (cycle >= 321 && cycle <= 340)
            {
                // Após as buscas, $2004 continua expondo a OAM secundária.
                oamDataBusLatch = secondaryOam[secondaryOamAddress & 0x1F];
            }
        }

        // O sinal que inicia a contagem X dos sprites é gerado no dot 339
        // apenas com rendering ativo. Sem ele, os shifters começam a emitir
        // imediatamente quando a renderização voltar a ser habilitada.
        if (scanline >= -1 && scanline < 240 && cycle == 339 && !renderingEnabled)
        {
            for (auto &sprite : nextBank())
                sprite.xCounter = 0;
        }

        if (cycle == 0)
        {
            // Sem busca de padrões, os shifters da linha anterior continuam
            // disponíveis quando a renderização for reativada.
            if (spriteFetchOccurred)
            {
                activeSpriteBank ^= 1;
                scanlineSpriteCount = std::min(nextScanlineSpriteCount, 8);
                if (unlimitedSprites && scanlineSpriteCount == 8)
                    prepareExtraSprites();
            }
            else if (scanlineSpriteCount > 8)
                scanlineSpriteCount = 8;
            spriteFetchOccurred = false;
            nextScanlineSpriteCount = 0;

            if (renderingEnabled && scanline >= 0 && scanline < 240 && bus)
                bus->ppuScanlineStart();
        }

        // Só processamos renderização nos ciclos visíveis (1-256) e scanlines visíveis (0-239)
        if (scanline >= 0 && scanline < 240 && cycle >= 1 && cycle <= 256)
        {
            uint8_t pixel = 0;
            if (scanlineSpriteCount)
            {
                // O primeiro pixel de um quadro ímpar pode preceder a contagem X.
                const bool earlyPixel = scanline == 0 && cycle == 1 && oddFrameFirstPixel && renderingEnabled;
                if (renderingEnabled && (spriteXClocks >= nextSpriteX || earlyPixel))
                    pixel = shiftSprites(earlyPixel);
                if (scanlineSpriteCount > 8 && unlimitedSprites && !pixel)
                    pixel = extraSpritePixels[cycle - 1];
                // O contador X continua durante forced blanking, mas os padrões param.
                if (!earlyPixel)
                    ++spriteXClocks;
                if (cycle == 256)
                    synchronizeSpriteCounters();
            }

            const bool bgShouldRender = (activeMask & 0x08) && (cycle > 8 || (activeMask & 0x02));
            const uint8_t bgSample = bgShouldRender ? (bgShifters >> (4 * (15 - fineX))) & 15 : 0;
            const uint8_t bgPixelColor = bgSample & 3;

            const auto offset = scanline * 256 + cycle - 1;
            uint32_t background = renderPalette[tilesEnabled ? bgSample : 0];
            // Em forced blank, v pode apontar diretamente para uma cor da paleta.
            if (!renderingEnabled && (vramAddr & 0x3f00) == 0x3f00)
                background = readPalette(vramAddr) & colorMask;
            uint32_t spriteSample = 0;

            if (pixel && (activeMask & 0x10) && (cycle > 8 || (activeMask & 0x04)))
            {
                // Só o pipeline de hardware pode gerar o hit, exceto no último pixel.
                if ((pixel & SpriteZeroPixel) && bgPixelColor && cycle < 256 && !(ppuStatus & 0x40))
                    sprite0HitPending = true;

                if (spritesEnabled)
                {
                    spriteSample = VideoDot::SpriteVisible | (renderPalette[16 + (pixel & 15)] << 8);
                    if (pixel & 0x20)
                        spriteSample |= VideoDot::BehindBackground;
                }
            }

            const unsigned bank = paletteBank + emphasisBank;
            const auto visibleColor = [&]
            {
                const bool spriteWins = spriteSample && (!bgPixelColor || !(spriteSample & VideoDot::BehindBackground));
                return spriteWins ? (spriteSample >> 8) & 63 : background;
            };
            if (const auto *vs = vsSystem())
            {
                // Both VideoDot::resolve and the GPU accept pre-resolved ARGB.
                const uint32_t rgb = vs->palette(ppuMask >> 5)[visibleColor()];
                if (raster.empty())
                    frameBuffer[offset] = rgb;
                else
                    raster[offset] = rgb;
            }
            else if (raster.empty())
                frameBuffer[offset] = VideoDot::colors[bank * 64 + visibleColor()];
            else
                raster[offset] = (bank << 16) | background | spriteSample |
                                 (bgPixelColor ? VideoDot::BackgroundOpaque : 0u);

            if (cycle == zapperNextDot)
                sampleZapper(visibleColor());
        }

        if (renderingEnabled)
        {
            if ((cycle >= 1 && cycle <= 256) || (cycle >= 321 && cycle <= 336))
            {
                updateShifters();
            }
        }

        ppuDataReadCollisionThisDot = false;

        // Em quadros ímpares com rendering ativo, o hardware pula o dot 340
        // do pré-render: depois de processar o dot 339, vai direto ao próximo
        // quadro (scanline 0, dot 0).
        if (!pal && scanline == -1 && cycle == 339 && renderingEnabled && (frameCounter % 2 != 0) && !vsSystem())
        {
            oddFrameFirstPixel = true;
            cycle = 0;
            scanline = 0;
            if (zapperX >= 0)
                prepareZapperLine(340);
            return;
        }

        cycle++;
        if (cycle >= 341)
        {
            cycle = 0;
            if (scanline == -1)
                oddFrameFirstPixel = false;
            scanline++;

            if (scanline >= (pal ? 311 : 261))
            {
                scanline = -1;
                frameCounter++;
            }
            if (zapperX >= 0)
                prepareZapperLine(341);
        }
    }

    void PPU::reset()
    {
        vram.reset();
        std::fill(paletteTable.begin(), paletteTable.end(), 0x00);

        ppuCtrl = 0x00;
        ppuMask = 0x00;
        updateColorMask();
        renderMaskDelay = 0;
        effectiveRenderMask = 0x00;
        ppuStatus = 0x00; // O ideal é resetar para algum estado, mas bit 7 costuma manter
        suppressVblank = false;
        oamAddr = 0x00;
        oamDataBusLatch = 0xFF;
        addressLatch = 0;
        ppuIoBusLatch = 0x00;
        ppuIoBusDecayCounters.fill(0);
        ppuIoBusDecayElapsed = 0;
        ppuIoBusDecayNext = 0;
        resetRegisterWriteLockoutDots = pal ? 106022u : PpuRegisterWriteLockoutDots;
        // Bio Hazard ativa NMI antes do fim do reset e espera por ela em $FCA5.
        if (bus && bus->cart && bus->cart->getMapperId() == 15 && bus->cart->getRomHash() == "BABE5C1C")
            resetRegisterWriteLockoutDots = 0;
        vramAddr = 0;
        pendingMapperRead = 0xFFFF;
        pendingPpuDataReadDots = 0;
        lastRenderingFetchValue = 0;
        ppuDataReadCollisionThisDot = false;
        pendingAddressTransferDots = 0;
        tempAddr = 0;
        fineX = 0;
        pendingScrollConflictAxes = 0;
        pendingScrollConflictScanline = -2;
        pendingScrollConflictCycle = -1;
        sprite0HitPending = false;
        spriteOverflowPending = false;
        scanline = -1;
        cycle = 0;
        spriteXClocks = nextSpriteX = 0;
        scanlineSpriteCount = 0;
        nextScanlineSpriteCount = 0;
        spriteFetchOccurred = false;
        spriteZeroOnNextScanline = false;
        oddFrameFirstPixel = false;
        spriteEvaluationIndex = 0;
        spriteEvaluationStartIndex = 0;
        spriteEvaluationByteIndex = 0;
        spriteEvaluationBytesCopied = 0;
        spriteEvaluationLatch = 0xFF;
        secondaryOamAddress = 0;
        secondaryOamIncrementFrozen = false;
        secondaryOamClearAddress = 0;
        pendingOamCorruptionRow = 0xFF;
        spriteEvaluationComplete = false;
        activeSpriteBank = 0;
        currentBank().fill(SpriteFetchUnit{});
        nextBank().fill(SpriteFetchUnit{});
        secondaryOam.fill(0xFF);
        frameCounter = 0;
        frameComplete = false;
        nmi = false;
        zapperX = zapperY = -1;
        prepareZapperLine(0);

        bgNextTileId = 0x00;
        bgNextTileAttr = 0x00;
        bgNextTileLsb = 0x00;
        bgNextTileMsb = 0x00;
        bgShifters = 0;

        // Limpa o buffer de imagem para preto ao resetar/descarregar
        std::fill(oamMemory.begin(), oamMemory.end(), 0xFF); // Move sprites para fora da tela
        std::fill(frameBuffer.begin(), frameBuffer.end(), 0xFF000000);
        std::fill(raster.begin(), raster.end(), 0xFF000000);
    }

    void PPU::saveState(std::ostream &os)
    {
        synchronizePpuIoBusDecay();
        synchronizeSpriteCounters();
        vram.saveState(os);
        os.write(reinterpret_cast<const char *>(&ppuCtrl), sizeof(ppuCtrl));
        os.write(reinterpret_cast<const char *>(&ppuMask), sizeof(ppuMask));
        // Mantém a ordem original da fila no snapshot, do mais novo ao mais antigo.
        for (unsigned shift = 0; shift < 32; shift += 8)
            os.put(static_cast<char>(renderMaskDelay >> shift));
        os.write(reinterpret_cast<const char *>(&effectiveRenderMask), sizeof(effectiveRenderMask));
        // O último bit livre sinaliza uma extensão opcional no fim da PPU.
        // Estados antigos e snapshots sem exposição mantêm o layout original.
        const bool saveZapper = (zapperCharge || cycle < zapperLightUntil) && zapperConnected();
        const uint8_t savedStatus = static_cast<uint8_t>((ppuStatus & 0xE0) | (suppressVblank ? 1 : 0) |
                                                         (spriteFetchOccurred ? 2 : 0) |
                                                         (spriteOverflowPending ? 4 : 0) |
                                                         (secondaryOamIncrementFrozen ? 8 : 0) |
                                                         (saveZapper ? ZapperStateFlag : 0));
        os.write(reinterpret_cast<const char *>(&savedStatus), sizeof(savedStatus));
        os.write(reinterpret_cast<const char *>(&oamAddr), sizeof(oamAddr));
        os.write(reinterpret_cast<const char *>(&oamDataBusLatch), sizeof(oamDataBusLatch));
        os.write(reinterpret_cast<const char *>(&addressLatch), sizeof(addressLatch));
        os.write(reinterpret_cast<const char *>(&vramAddr), sizeof(vramAddr));
        os.write(reinterpret_cast<const char *>(&tempAddr), sizeof(tempAddr));
        os.write(reinterpret_cast<const char *>(&fineX), sizeof(fineX));
        os.write(reinterpret_cast<const char *>(&dataBuffer), sizeof(dataBuffer));
        os.write(reinterpret_cast<const char *>(&ppuIoBusLatch), sizeof(ppuIoBusLatch));
        os.write(reinterpret_cast<const char *>(ppuIoBusDecayCounters.data()),
                 ppuIoBusDecayCounters.size() * sizeof(ppuIoBusDecayCounters[0]));
        os.write(reinterpret_cast<const char *>(&resetRegisterWriteLockoutDots), sizeof(resetRegisterWriteLockoutDots));
        os.write(reinterpret_cast<const char *>(&scanline), sizeof(scanline));
        os.write(reinterpret_cast<const char *>(&cycle), sizeof(cycle));
        os.write(reinterpret_cast<const char *>(&frameCounter), sizeof(frameCounter));
        os.write(reinterpret_cast<const char *>(&nmi), sizeof(nmi));

        // Save pipeline state
        os.write(reinterpret_cast<const char *>(&bgNextTileId), sizeof(bgNextTileId));
        os.write(reinterpret_cast<const char *>(&bgNextTileAttr), sizeof(bgNextTileAttr));
        os.write(reinterpret_cast<const char *>(&bgNextTileLsb), sizeof(bgNextTileLsb));
        os.write(reinterpret_cast<const char *>(&bgNextTileMsb), sizeof(bgNextTileMsb));
        // Preserva o formato original dos quatro planos de 16 bits no snapshot.
        for (unsigned plane = 0; plane < 4; ++plane)
        {
            uint16_t bits = 0;
            for (unsigned i = 0; i < 16; ++i)
                bits |= ((bgShifters >> (4 * i + plane)) & 1u) << i;
            os.write(reinterpret_cast<const char *>(&bits), sizeof(bits));
        }

        os.write(reinterpret_cast<const char *>(&sprite0HitPending), sizeof(sprite0HitPending));
        os.write(reinterpret_cast<const char *>(&scanlineSpriteCount), sizeof(scanlineSpriteCount));
        os.write(reinterpret_cast<const char *>(&nextScanlineSpriteCount), sizeof(nextScanlineSpriteCount));
        os.write(reinterpret_cast<const char *>(&spriteEvaluationIndex), sizeof(spriteEvaluationIndex));
        os.write(reinterpret_cast<const char *>(&spriteEvaluationStartIndex), sizeof(spriteEvaluationStartIndex));
        os.write(reinterpret_cast<const char *>(&spriteEvaluationByteIndex), sizeof(spriteEvaluationByteIndex));
        os.write(reinterpret_cast<const char *>(&spriteEvaluationBytesCopied), sizeof(spriteEvaluationBytesCopied));
        os.write(reinterpret_cast<const char *>(&spriteEvaluationLatch), sizeof(spriteEvaluationLatch));
        os.write(reinterpret_cast<const char *>(&secondaryOamAddress), sizeof(secondaryOamAddress));
        os.write(reinterpret_cast<const char *>(&spriteEvaluationComplete), sizeof(spriteEvaluationComplete));
        os.write(reinterpret_cast<const char *>(secondaryOam.data()), secondaryOam.size());
        // O snapshot mantém a ordem lógica das linhas, independente do banco ativo.
        os.write(reinterpret_cast<const char *>(currentBank().data()), sizeof(SpriteBank));
        os.write(reinterpret_cast<const char *>(nextBank().data()), sizeof(SpriteBank));
        os.write(reinterpret_cast<const char *>(oamMemory.data()), oamMemory.size());
        os.write(reinterpret_cast<const char *>(paletteTable.data()), paletteTable.size());
        os.write(reinterpret_cast<const char *>(getFrameBuffer()), frameBuffer.size() * sizeof(frameBuffer[0]));
        os.write(reinterpret_cast<const char *>(&tilesEnabled), sizeof(tilesEnabled));
        os.write(reinterpret_cast<const char *>(&spritesEnabled), sizeof(spritesEnabled));
        os.write(reinterpret_cast<const char *>(&pendingMapperRead), sizeof(pendingMapperRead));
        os.write(reinterpret_cast<const char *>(&pendingAddressTransferDots), sizeof(pendingAddressTransferDots));
        os.write(reinterpret_cast<const char *>(&secondaryOamClearAddress), sizeof(secondaryOamClearAddress));
        os.write(reinterpret_cast<const char *>(&pendingOamCorruptionRow), sizeof(pendingOamCorruptionRow));
        os.write(reinterpret_cast<const char *>(&spriteZeroOnNextScanline), sizeof(spriteZeroOnNextScanline));
        os.write(reinterpret_cast<const char *>(&oddFrameFirstPixel), sizeof(oddFrameFirstPixel));
        os.write(reinterpret_cast<const char *>(&pendingPpuDataReadDots), sizeof(pendingPpuDataReadDots));
        os.write(reinterpret_cast<const char *>(&lastRenderingFetchValue), sizeof(lastRenderingFetchValue));
        if (saveZapper)
        {
            const uint16_t remaining = std::max(0, zapperLightUntil - cycle);
            os.put(zapperX);
            os.put(zapperY);
            os.write(reinterpret_cast<const char *>(&remaining), sizeof(remaining));
            os.write(reinterpret_cast<const char *>(&zapperCharge), sizeof(zapperCharge));
        }
    }

    void PPU::loadState(std::istream &is)
    {
        ppuDataReadCollisionThisDot = false;
        pendingScrollConflictAxes = 0;
        pendingScrollConflictScanline = -2;
        pendingScrollConflictCycle = -1;
        spriteXClocks = nextSpriteX = 0;
        vram.loadState(is);
        is.read(reinterpret_cast<char *>(&ppuCtrl), sizeof(ppuCtrl));
        is.read(reinterpret_cast<char *>(&ppuMask), sizeof(ppuMask));
        renderMaskDelay = 0;
        for (unsigned shift = 0; shift < 32; shift += 8)
            renderMaskDelay |= static_cast<uint32_t>(static_cast<uint8_t>(is.get())) << shift;
        is.read(reinterpret_cast<char *>(&effectiveRenderMask), sizeof(effectiveRenderMask));
        is.read(reinterpret_cast<char *>(&ppuStatus), sizeof(ppuStatus));
        const uint8_t savedStatusLow = ppuStatus & 0x1F;
        suppressVblank = (savedStatusLow & 1) != 0;
        spriteFetchOccurred = (savedStatusLow & 2) != 0;
        spriteOverflowPending = (savedStatusLow & 4) != 0;
        secondaryOamIncrementFrozen = (savedStatusLow & 8) != 0;
        ppuStatus &= 0xE0;
        is.read(reinterpret_cast<char *>(&oamAddr), sizeof(oamAddr));
        is.read(reinterpret_cast<char *>(&oamDataBusLatch), sizeof(oamDataBusLatch));
        is.read(reinterpret_cast<char *>(&addressLatch), sizeof(addressLatch));
        is.read(reinterpret_cast<char *>(&vramAddr), sizeof(vramAddr));
        is.read(reinterpret_cast<char *>(&tempAddr), sizeof(tempAddr));
        is.read(reinterpret_cast<char *>(&fineX), sizeof(fineX));
        is.read(reinterpret_cast<char *>(&dataBuffer), sizeof(dataBuffer));
        is.read(reinterpret_cast<char *>(&ppuIoBusLatch), sizeof(ppuIoBusLatch));
        is.read(reinterpret_cast<char *>(ppuIoBusDecayCounters.data()),
                ppuIoBusDecayCounters.size() * sizeof(ppuIoBusDecayCounters[0]));
        ppuIoBusDecayElapsed = 0;
        synchronizePpuIoBusDecay();
        is.read(reinterpret_cast<char *>(&resetRegisterWriteLockoutDots), sizeof(resetRegisterWriteLockoutDots));
        is.read(reinterpret_cast<char *>(&scanline), sizeof(scanline));
        is.read(reinterpret_cast<char *>(&cycle), sizeof(cycle));
        is.read(reinterpret_cast<char *>(&frameCounter), sizeof(frameCounter));
        readStateBool(is, nmi);

        // Load pipeline state
        is.read(reinterpret_cast<char *>(&bgNextTileId), sizeof(bgNextTileId));
        is.read(reinterpret_cast<char *>(&bgNextTileAttr), sizeof(bgNextTileAttr));
        is.read(reinterpret_cast<char *>(&bgNextTileLsb), sizeof(bgNextTileLsb));
        is.read(reinterpret_cast<char *>(&bgNextTileMsb), sizeof(bgNextTileMsb));
        bgShifters = 0;
        for (unsigned plane = 0; plane < 4; ++plane)
        {
            uint16_t bits = 0;
            is.read(reinterpret_cast<char *>(&bits), sizeof(bits));
            const uint64_t high = patternPlane[bits >> 8];
            bgShifters |= ((high << 32) | patternPlane[bits & 255]) << plane;
        }

        readStateBool(is, sprite0HitPending);
        is.read(reinterpret_cast<char *>(&scanlineSpriteCount), sizeof(scanlineSpriteCount));
        is.read(reinterpret_cast<char *>(&nextScanlineSpriteCount), sizeof(nextScanlineSpriteCount));
        is.read(reinterpret_cast<char *>(&spriteEvaluationIndex), sizeof(spriteEvaluationIndex));
        is.read(reinterpret_cast<char *>(&spriteEvaluationStartIndex), sizeof(spriteEvaluationStartIndex));
        is.read(reinterpret_cast<char *>(&spriteEvaluationByteIndex), sizeof(spriteEvaluationByteIndex));
        is.read(reinterpret_cast<char *>(&spriteEvaluationBytesCopied), sizeof(spriteEvaluationBytesCopied));
        is.read(reinterpret_cast<char *>(&spriteEvaluationLatch), sizeof(spriteEvaluationLatch));
        is.read(reinterpret_cast<char *>(&secondaryOamAddress), sizeof(secondaryOamAddress));
        readStateBool(is, spriteEvaluationComplete);
        is.read(reinterpret_cast<char *>(secondaryOam.data()), secondaryOam.size());
        activeSpriteBank = 0;
        is.read(reinterpret_cast<char *>(currentBank().data()), sizeof(SpriteBank));
        is.read(reinterpret_cast<char *>(nextBank().data()), sizeof(SpriteBank));
        is.read(reinterpret_cast<char *>(oamMemory.data()), oamMemory.size());
        is.read(reinterpret_cast<char *>(paletteTable.data()), paletteTable.size());
        updateColorMask();
        is.read(reinterpret_cast<char *>(frameBuffer.data()), frameBuffer.size() * sizeof(frameBuffer[0]));
        if (!raster.empty())
            std::copy(frameBuffer.begin(), frameBuffer.end(), raster.begin());
        readStateBool(is, tilesEnabled);
        readStateBool(is, spritesEnabled);
        is.read(reinterpret_cast<char *>(&pendingMapperRead), sizeof(pendingMapperRead));
        is.read(reinterpret_cast<char *>(&pendingAddressTransferDots), sizeof(pendingAddressTransferDots));
        is.read(reinterpret_cast<char *>(&secondaryOamClearAddress), sizeof(secondaryOamClearAddress));
        is.read(reinterpret_cast<char *>(&pendingOamCorruptionRow), sizeof(pendingOamCorruptionRow));
        readStateBool(is, spriteZeroOnNextScanline);
        readStateBool(is, oddFrameFirstPixel);
        is.read(reinterpret_cast<char *>(&pendingPpuDataReadDots), sizeof(pendingPpuDataReadDots));
        is.read(reinterpret_cast<char *>(&lastRenderingFetchValue), sizeof(lastRenderingFetchValue));
        if (is && ((suppressVblank && (scanline != 241 || cycle != 1)) ||
                   (pendingMapperRead != 0xFFFF && pendingMapperRead >= 0x3000) || pendingAddressTransferDots > 4 ||
                   pendingPpuDataReadDots > 6 ||
                   scanline < -1 || scanline > (pal ? 310 : 260) || cycle < 0 || cycle > 340 ||
                   fineX > 7 || addressLatch > 1 ||
                   scanlineSpriteCount < 0 || scanlineSpriteCount > 64 ||
                   nextScanlineSpriteCount < 0 || nextScanlineSpriteCount > 64 ||
                   spriteEvaluationIndex > 64 || spriteEvaluationStartIndex > 63 ||
                   spriteEvaluationByteIndex > 3 || spriteEvaluationBytesCopied > 3 ||
                   secondaryOamAddress > secondaryOam.size() || secondaryOamClearAddress > 31 ||
                   (pendingOamCorruptionRow != 0xFF && pendingOamCorruptionRow > 31)))
            is.setstate(std::ios::failbit);
        zapperLightUntil = 0;
        prepareZapperLine(0);
        if (is && (savedStatusLow & ZapperStateFlag))
        {
            const int x = is.get(), y = is.get();
            uint16_t remaining = 0, charge = 0;
            is.read(reinterpret_cast<char *>(&remaining), sizeof(remaining));
            is.read(reinterpret_cast<char *>(&charge), sizeof(charge));
            if (!is || y >= 240 || remaining > ZapperMaxDots || charge > 5 * 255)
                is.setstate(std::ios::failbit);
            else if (zapperConnected())
            {
                setZapperPos(x, y);
                zapperLightUntil = cycle + remaining;
                zapperCharge = charge;
            }
        }
        if (is && scanlineSpriteCount > 8)
            indexExtraSprites();
    }
}