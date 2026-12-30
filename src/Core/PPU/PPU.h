#pragma once

#include <cstdint>
#include <array>
#include <memory>
#include <vector>
#include "Common/Common.h"
#include "Core/Memory/VRAM/VRAM.h"
#include <iostream>

namespace R2NES::Core
{
    class Bus;

    class PPU
    {
    public:
        PPU();
        ~PPU();

        // Comunicação com o barramento da CPU ($2000 - $2007)
        uint8_t cpuRead(uint16_t addr, bool readOnly = false);
        void cpuWrite(uint16_t addr, uint8_t data);
        using CpuReadPhaseCallback = void (*)(void *);
        void setCpuReadPhaseCallback(CpuReadPhaseCallback callback, void *context)
        {
            cpuReadPhaseCallback = callback;
            cpuReadPhaseContext = context;
        }
        bool nmi = false;

        // Comunicação com o barramento interno da PPU ($0000 - $3FFF)
        uint8_t ppuRead(uint16_t addr, PpuReadContext context = PpuReadContext::Cpu) const;
        uint8_t ppuReadSprite(uint16_t addr) const;
        void ppuWrite(uint16_t addr, uint8_t data);

        void setPAL(bool enabled) { pal = enabled; }
        void clock();
        void reset();
        void connectBus(Bus *bus);
        bool isFrameComplete() const { return frameComplete; }

        // Zapper Interface
        void setZapperPos(int x, int y)
        {
            zapperX = x;
            zapperY = y;
        }
        bool getZapperLightSense() const { return zapperLightDetected; }

        void clearFrameComplete() { frameComplete = false; }
        void setUnlimitedSprites(bool enabled)
        {
            unlimitedSprites = enabled;
            if (enabled)
                indexSprites();
        }

        void setTilesEnabled(bool enabled) { tilesEnabled = enabled; }
        void setSpritesEnabled(bool enabled) { spritesEnabled = enabled; }

        // Serialização para Save / Load states
        void saveState(std::ostream &os);
        void loadState(std::istream &is);

        const std::array<uint8_t, 32> &getPaletteTable() const { return paletteTable; }
        VRAM &getVram();
        const std::array<uint8_t, 256> &getOamMemory() const { return oamMemory; }
        static const uint32_t *getSystemPalette();

        static void setSystemPalette(PaletteType type);

        // Retorna um buffer de pixels ARGB para um Pattern Table específico
        // patternTableIndex: 0 para Pattern Table 0 ($0000-$0FFF), 1 para Pattern Table 1 ($1000-$1FFF)
        std::vector<uint32_t> getPatternTablePixels(uint8_t patternTableIndex, uint8_t paletteIndex = 0) const;

        // Retorna o ponteiro para o buffer de pixels (256x240)
        const uint32_t *getFrameBuffer() const;
        // Alterna a captura de camadas e devolve o quadro no formato solicitado.
        const uint32_t *videoOutput(bool layers);

    private:
        CpuReadPhaseCallback cpuReadPhaseCallback = nullptr;
        void *cpuReadPhaseContext = nullptr;
        bool pal = false;
        Bus *bus = nullptr;
        VRAM vram; // Name Tables gerenciadas pela classe que você criou

        // Paletas internas (32 bytes)
        // 0x3F00-0x3F0F: Paletas de fundo
        // 0x3F10-0x3F1F: Paletas de sprites
        std::array<uint8_t, 32> paletteTable;

        // Memória OAM (Object Attribute Memory) - 64 sprites * 4 bytes
        std::array<uint8_t, 256> oamMemory;

        // O buffer ARGB continua disponível para estados, miniaturas e filtros.
        mutable std::array<uint32_t, 256 * 240> frameBuffer;
        std::vector<uint32_t> raster;

        // Zapper State
        int zapperX = -1, zapperY = -1;
        bool zapperLightDetected = false;

        // Paleta de cores do NES (64 cores ARGB)
        static const uint32_t *currentPalette;

        // Registradores e buffers internos
        uint8_t ppuCtrl = 0x00; // PPUCTRL ($2000)
        uint8_t ppuMask = 0x00; // PPUMASK ($2001) - Controla renderização
        // Os bits de habilitação do background e dos sprites chegam ao circuito
        // de rendering alguns dots depois da escrita em PPUMASK.
        std::array<uint8_t, 4> renderMaskDelay{};
        uint8_t effectiveRenderMask = 0x00;
        uint8_t oamAddr = 0x00;
        uint8_t oamDataBusLatch = 0xFF;
        uint8_t ppuStatus = 0x00;
        bool suppressVblank = false;
        uint8_t addressLatch = 0x00;
        uint8_t dataBuffer = 0x00;
        // Fetches são resolvidos pelo pipeline no dot ímpar; /RD ocorre no seguinte.
        uint16_t pendingMapperRead = 0xFFFF;
        // Contagem até a transferência t -> v iniciada pela CPU em rendering.
        uint8_t pendingAddressTransferDots = 0;
        uint8_t pendingPpuDataReadDots = 0;
        uint8_t lastRenderingFetchValue = 0;
        // Sinal transitório, válido apenas dentro de uma chamada a clock().
        bool ppuDataReadCollisionThisDot = false;
        uint8_t ppuIoBusLatch = 0x00;
        // Tempo restante, em dots da PPU, até cada bit aberto cair para zero.
        std::array<uint32_t, 8> ppuIoBusDecayCounters{};
        // Contadores relativos à última sincronização. Estes dois valores são
        // derivados e não alteram o formato dos savestates.
        uint32_t ppuIoBusDecayElapsed = 0;
        uint32_t ppuIoBusDecayNext = 0;
        // $2000, $2001, $2005 e $2006 ignoram escritas durante a inicialização.
        uint32_t resetRegisterWriteLockoutDots = 0;

        // Registradores Internos (Loopy's Registers)
        uint16_t vramAddr = 0x0000; // v: Endereço de VRAM atual (15 bits)
        uint16_t tempAddr = 0x0000; // t: Endereço de VRAM temporário (15 bits)
        uint8_t fineX = 0x00;       // x: Scroll fino horizontal (3 bits)

        // O acesso da CPU aplica o conflito; o próximo clock consome o eixo
        // para não repetir a operação interna do mesmo dot.
        static constexpr uint8_t ScrollConflictX = 0x01;
        static constexpr uint8_t ScrollConflictY = 0x02;
        uint8_t pendingScrollConflictAxes = 0;
        int16_t pendingScrollConflictScanline = -2;
        int16_t pendingScrollConflictCycle = -1;

        // O hit é sinalizado um dot depois da composição do pixel coincidente.
        // O bit de status permanece setado até o início do pré-render.
        bool sprite0HitPending = false;
        bool spriteOverflowPending = false;

        // Estado da renderização
        int16_t scanline = 0;
        int16_t cycle = 0;

        struct SpriteFetchUnit
        {
            uint8_t oamIndex = 0xFF;
            uint8_t y = 0xFF;
            uint8_t tile = 0xFF;
            uint8_t attributes = 0xFF;
            uint8_t x = 0xFF;
            uint8_t xCounter = 0;
            uint8_t row = 0x00;
            uint16_t patternAddress = 0x0000;
            uint8_t patternLow = 0x00;
            uint8_t patternHigh = 0x00;
        };

        // Sprite evaluation for the next scanline and the eight hardware fetch units.
        // Additional entries are used only by the unlimited-sprites debug option.
        std::array<SpriteFetchUnit, 64> currentSprites{};
        std::array<SpriteFetchUnit, 64> nextSprites{};
        // Índice derivado, sem impacto no formato dos save states.
        std::array<uint8_t, 256> firstSpriteAtX{};
        void indexSprites();
        int scanlineSpriteCount = 0;
        int nextScanlineSpriteCount = 0;
        bool spriteFetchOccurred = false;
        // Latch de identidade do sprite zero e pixel antecipado pelo dot omitido.
        bool spriteZeroOnNextScanline = false;
        bool oddFrameFirstPixel = false;
        std::array<uint8_t, 32> secondaryOam{};
        uint8_t spriteEvaluationIndex = 0;       // n: índice do sprite na OAM primária (0-64)
        uint8_t spriteEvaluationStartIndex = 0;  // n inicial obtido de OAMADDR no dot 65
        uint8_t spriteEvaluationByteIndex = 0;   // m: byte atual do sprite (0-3)
        uint8_t spriteEvaluationBytesCopied = 0; // Bytes copiados para o sprite atual na OAM secundária
        uint8_t spriteEvaluationLatch = 0xFF;
        uint8_t secondaryOamAddress = 0;
        bool secondaryOamIncrementFrozen = false;
        // Endereço da OAM2 durante a limpeza e cópia pendente de linha OAM.
        uint8_t secondaryOamClearAddress = 0;
        uint8_t pendingOamCorruptionRow = 0xFF;
        bool spriteEvaluationComplete = false;

        bool frameComplete = false;
        bool unlimitedSprites = false;
        uint32_t frameCounter = 0;
        bool tilesEnabled = true;
        bool spritesEnabled = true;

        // Métodos auxiliares para Loopy Registers
        void incrementScrollX();
        void incrementScrollY();
        static uint16_t incrementScrollXAddress(uint16_t address);
        static uint16_t incrementScrollYAddress(uint16_t address);
        uint8_t scrollIncrementAxesAtCurrentDot() const;
        void applyScrollBusConflict(uint16_t incrementedAddress, uint8_t axes, bool reloadAddress);
        void applyAddressTransfer();
        void transferAddressX();
        void transferAddressY();
        void loadBackgroundShifters();
        void updateShifters();
        uint8_t ppuFetch(uint16_t addr, PpuReadContext context = PpuReadContext::Background);
        uint8_t ppuFetchSprite(uint16_t addr);
        uint8_t readPalette(uint16_t addr) const;
        uint8_t effectivePpuMask() const;
        void drivePpuIoBus(uint8_t value, uint8_t drivenBits);
        void clockPpuIoBusDecay();
        void synchronizePpuIoBusDecay();
        void incrementDataAddress();
        bool isRenderingOamAccess() const;
        bool isRenderingActive() const;
        void driveRenderingAddress();

        // Background Latches
        uint8_t bgNextTileId = 0x00;
        uint8_t bgNextTileAttr = 0x00;
        uint8_t bgNextTileLsb = 0x00;
        uint8_t bgNextTileMsb = 0x00;

        // Background Shift Registers
        uint16_t bgShifterPatternLow = 0x0000;
        uint16_t bgShifterPatternHigh = 0x0000;
        uint16_t bgShifterAttrLow = 0x0000;
        uint16_t bgShifterAttrHigh = 0x0000;
    };
}