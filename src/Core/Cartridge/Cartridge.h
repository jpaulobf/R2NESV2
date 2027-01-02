#pragma once
#include "Common/Common.h"
#include "Core/Cartridge/Mappers/Mapper.h"
#include "Core/Cartridge/ROM/CHRROM.h"
#include "Core/Cartridge/ROM/PRGROM.h"
#include "Core/Cartridge/UNIF.h"
#include "Core/IO/VsSystem.h"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <sstream>

namespace R2NES::Core
{
    class Cartridge
    {
    public:
        // Diagnóstico opcional, inclusive se a imagem for rejeitada.
        struct LoadInfo
        {
            int mapper = -1, submapper = -1;
            bool missingMapper = false;
            UNIFBoard unif;
            std::string unifError;
        };
        explicit Cartridge(const std::vector<uint8_t> &rom, LoadInfo *info = nullptr);
        virtual ~Cartridge();

        // Leitura/Escrita do lado da CPU
        bool cpuRead(uint16_t addr, uint8_t &data, bool readOnly = false) const
        {
            if (addr >= 0x8000 && directPrg)
            {
                const uint32_t bank = (*directPrg)[(addr - 0x8000) >> 13];
                data = prgROM->read((bank << 13) | (addr & 0x1FFF));
                return true;
            }
            return readMappedCpu(addr, data, readOnly);
        }
        void cpuReadOccurred(uint16_t addr, uint8_t data)
        {
            if (observesCpuReads && pMapper)
                pMapper->onCpuRead(addr, data);
        }
        bool cpuWrite(uint16_t addr, uint8_t data, uint32_t systemClockCounter,
                      std::optional<uint32_t> cpuCycleCounter = std::nullopt);

        // Leitura/Escrita do lado da PPU (Gráficos)
        bool ppuRead(uint16_t addr, uint8_t &data, uint32_t systemClockCounter,
                     PpuReadContext context = PpuReadContext::Cpu) const;
        bool ppuPeek(uint16_t addr, uint8_t &data, uint32_t systemClockCounter,
                     PpuReadContext context = PpuReadContext::Cpu) const;
        bool ppuReadSprite(uint16_t addr, uint8_t &data, uint32_t systemClockCounter) const;
        bool ppuWrite(uint16_t addr, uint8_t data, uint32_t systemClockCounter);
        void ppuAddressUpdated(uint16_t addr, uint32_t systemClockCounter)
        {
            if (pMapper)
                pMapper->onPpuAddress(addr, systemClockCounter);
        }
        void ppuReadOccurred(uint16_t addr)
        {
            if (observesPpuReads && pMapper)
                pMapper->onPpuRead(addr);
        }
        void ppuScanlineStart();
        void ppuBackgroundTile(int16_t scanline, uint8_t column)
        {
            if (observesBackgroundTiles && pMapper)
                pMapper->onPpuBackgroundTile(scanline, column);
        }

        void saveState(std::ostream &os) const;
        void loadState(std::istream &is);

        // Retorna se o cartucho foi carregado com sucesso
        bool isValid() const { return imageValid; }

        // Retorna o hash CRC32 da ROM (excluindo o cabeçalho iNES)
        std::string getRomHash() const { return romHash; }
        VsSystem *vsSystem() const { return vs.get(); }
        RomRegion getRegion() const { return vs ? RomRegion::Ntsc : region; }
        uint16_t getMapperId() const { return mapperID; }

        // Chamados a cada ciclo pelo NES: mantém o encaminhamento visível
        // ao compilador, sem uma chamada intermediária fora de linha.
        void tick()
        {
            if (pMapper)
                pMapper->tick();
        }

        float expansionAudio() const
        {
            return pMapper ? pMapper->expansionAudio() : 0.0f;
        }

        void clearIrqFlag();

        // Retorna se o Mapper está solicitando uma interrupção (IRQ)
        bool getIrqFlag() const { return pMapper && pMapper->getIrqFlag(); }

        // Retorna o modo de espelhamento (Mirror Mode) definido pelo cartucho
        MirrorMode getMirrorMode() const;

        // Retorna o ponteiro para o Mapper do cartucho
        std::shared_ptr<Mapper> getMapper() { return pMapper; }

    private:
        std::string calculateRomHash(const std::vector<uint8_t> &buffer);
        bool loadFromBuffer(const std::vector<uint8_t> &buffer, LoadInfo &info);
        std::unique_ptr<PRGROM> prgROM;
        std::unique_ptr<CHRROM> chrROM;
        template <class T, class... Args>
        void createMapper(Args &&...args);
        bool readMappedCpu(uint16_t addr, uint8_t &data, bool readOnly) const;
        std::shared_ptr<Mapper> pMapper;
        // Tabela estática ou pertencente ao mapper, atualizada no próprio lugar.
        const std::array<uint32_t, 4> *directPrg = nullptr;
        bool observesCpuReads = false;
        bool observesPpuReads = false;
        bool observesBackgroundTiles = false;
        bool usesPpuReadContext = false;

        MirrorMode mirror = MirrorMode::HORIZONTAL;
        RomRegion region = RomRegion::Unknown;
        uint16_t mapperID = 0;
        uint16_t prgBanks = 0;
        uint16_t chrBanks = 0;
        bool mapper2BusConflicts = true;
        bool mapper3BusConflicts = true;
        bool mapper7BusConflicts = false;
        bool mapper34BusConflicts = false;
        std::unique_ptr<VsSystem> vs;
        std::string romHash;

        bool imageValid = false;
    };
}