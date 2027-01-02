#pragma once
#include "Core/Cartridge/Mappers/Mapper.h"
#include <array>
#include <memory>

namespace R2NES::Core
{
    // Front Fareast Super Magic Card em modo de jogo.
    class Mapper017 final : public Mapper
    {
    public:
        Mapper017(uint16_t prg, uint16_t chr, MirrorMode mirror, uint8_t submapper,
                  std::vector<uint8_t> image, const uint8_t *trainer);
        static bool supports(uint16_t prg, uint16_t chr, MirrorMode mirror, uint8_t submapper);
        bool cpuMapRead(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapPeek(uint16_t, uint32_t &, uint8_t &) override;
        bool cpuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        bool ppuMapRead(uint16_t, uint32_t &, uint8_t &, uint32_t) override;
        bool ppuMapWrite(uint16_t, uint32_t &, uint8_t, uint32_t) override;
        void onPpuAddress(uint16_t addr, uint32_t) override;
        void onPpuRead(uint16_t addr) override;
        void tick() override;
        bool getIrqFlag() const override { return pending; }
        MirrorMode getMirrorMode() override;
        void reset() override;
        void saveState(std::ostream &) override;
        void loadState(std::istream &) override;

    private:
        // Só páginas alteradas precisam ser copiadas e incluídas nos snapshots.
        using Page = std::array<uint8_t, 1024>;
        const std::vector<uint8_t> image;
        std::vector<std::unique_ptr<Page>> modified;
        uint8_t readMemory(unsigned offset) const;
        void writeMemory(unsigned offset, uint8_t data);
        unsigned prgOffset(uint16_t addr) const;
        unsigned ramOffset(uint16_t addr) const;
        unsigned prgPage(uint16_t addr) const;
        bool mapChr(uint16_t addr, uint32_t &mapped) const;
        void clockIrq();
        const MirrorMode initialMirror;
        uint16_t entry = 0;
        std::array<uint8_t, 512> trainer{};
        std::array<uint8_t, 0x9000> ram{}; // 4 KiB auxiliares + quatro bancos de 8 KiB.
        std::array<uint8_t, 4> prg{};
        std::array<uint8_t, 12> chr{};
        uint8_t mode = 0, control = 0, banking = 0, latch = 0, mmc4 = 0;
        uint16_t counter = 0;
        bool counting = false, pending = false, a12 = false, boot = false;
    };
}