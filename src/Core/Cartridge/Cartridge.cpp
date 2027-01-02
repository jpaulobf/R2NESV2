#include "Core/Cartridge/Cartridge.h"
#include "Core/Cartridge/RomFile.h"
#include "Core/Cartridge/Mappers/Mapper000.h"
#include "Core/Cartridge/Mappers/Mapper001.h"
#include "Core/Cartridge/Mappers/Mapper002.h"
#include "Core/Cartridge/Mappers/Mapper003.h"
#include "Core/Cartridge/Mappers/Mapper004.h"
#include "Core/Cartridge/Mappers/Mapper005.h"
#include "Core/Cartridge/Mappers/Mapper007.h"
#include "Core/Cartridge/Mappers/Mapper009.h"
#include "Core/Cartridge/Mappers/Mapper010.h"
#include "Core/Cartridge/Mappers/Mapper011.h"
#include "Core/Cartridge/Mappers/Mapper015.h"
#include "Core/Cartridge/Mappers/Mapper016.h"
#include "Core/Cartridge/Mappers/Mapper017.h"
#include "Core/Cartridge/Mappers/Mapper023.h"
#include "Core/Cartridge/Mappers/Mapper040.h"
#include "Core/Cartridge/Mappers/Mapper066.h"
#include "Core/Cartridge/Mappers/Mapper064.h"
#include "Core/Cartridge/Mappers/Mapper068.h"
#include "Core/Cartridge/Mappers/Mapper071.h"
#include "Core/Cartridge/Mappers/Mapper069.h"
#include "Core/Cartridge/Mappers/Mapper079.h"
#include "Core/Cartridge/Mappers/Mapper083.h"
#include "Core/Cartridge/Mappers/Mapper088.h"
#include "Core/Cartridge/Mappers/Mapper034.h"
#include "Core/Cartridge/Mappers/Mapper132.h"
#include "Core/Cartridge/Mappers/Mapper143.h"
#include "Core/Cartridge/Mappers/Mapper147.h"
#include "Core/Cartridge/Mappers/Mapper150.h"
#include "Core/Cartridge/UNIF.h"
#include "Core/Cartridge/Mappers/Mapper090.h"
#include "Core/Cartridge/Mappers/Mapper091.h"
#include "Core/Cartridge/Mappers/Mapper099.h"
#include "Core/Cartridge/Mappers/VsBoard.h"
#include "Core/Cartridge/Mappers/Mapper118.h"
#include "Core/Cartridge/Mappers/Mapper187.h"
#include "Core/Cartridge/Mappers/Mapper189.h"
#include "Core/Cartridge/Mappers/Mapper212.h"
#include "Core/Cartridge/Mappers/Mapper228.h"
#include "Core/Cartridge/Mappers/Mapper244.h"
#include "Core/Cartridge/Mappers/Mapper164.h"
#include "Core/Cartridge/Mappers/Mapper202.h"
#include "Core/Cartridge/Mappers/Mapper058.h"
#include "Core/Cartridge/Mappers/Mapper210.h"
#include "Core/Cartridge/Mappers/Mapper211.h"
#include "Core/Cartridge/Mappers/Mapper051.h"
#include "Core/Cartridge/Mappers/Mapper052.h"
#include <algorithm>
#include <cstring>
#include <cctype>
#include <iomanip>
#include <iostream>
#include <limits>
#include <type_traits>
#include <utility>
#include <zlib.h>

namespace R2NES::Core
{
    // NES 2.0: contagem linear de bancos ou tamanho em bytes 2^E * (2*M+1).
    static bool decodeRomSize(uint8_t lsb, uint8_t msb, uint32_t unit, size_t &size)
    {
        uint64_t bytes = 0;
        if (msb != 0x0F)
            bytes = (uint64_t(msb) * 256 + lsb) * unit;
        else
        {
            const uint64_t base = uint64_t(1) << (lsb >> 2);
            const uint64_t multiplier = (lsb & 3) * 2 + 1;
            if (base > std::numeric_limits<uint64_t>::max() / multiplier)
                return false;
            bytes = base * multiplier;
        }
        if (bytes > std::numeric_limits<size_t>::max())
            return false;
        size = static_cast<size_t>(bytes);
        return true;
    }

    Cartridge::Cartridge(const std::vector<uint8_t> &rom, LoadInfo *info)
    {
        LoadInfo details;
        if (!rom.empty() && rom.size() <= MaxRomFileSize)
        {
            imageValid = loadFromBuffer(rom, details);
            if (imageValid && romHash.empty())
                romHash = calculateRomHash(rom);
        }
        if (info)
            *info = std::move(details);
    }

    Cartridge::~Cartridge() = default;

    void Cartridge::clearIrqFlag()
    {
        pMapper->clearIrqFlag();
    }

    template <class T, class... Args>
    void Cartridge::createMapper(Args &&...args)
    {
        auto mapper = std::make_shared<T>(std::forward<Args>(args)...);
        // Apenas placas cujas quatro janelas de 8 KiB já contêm os bancos físicos.
        if constexpr (std::is_same_v<T, Mapper004> || std::is_same_v<T, Mapper009> ||
                      std::is_same_v<T, Mapper010> || std::is_same_v<T, Mapper016> ||
                      std::is_same_v<T, Mapper064> || std::is_same_v<T, Mapper118>)
            directPrg = mapper->directPrgBanks();
        else if constexpr (std::is_same_v<T, Mapper000> || std::is_same_v<T, Mapper003> || std::is_same_v<T, Mapper143>)
        {
            static constexpr std::array<uint32_t, 4> mirrored{0, 1, 0, 1};
            static constexpr std::array<uint32_t, 4> linear{0, 1, 2, 3};
            directPrg = prgBanks == 1 ? &mirrored : prgBanks == 2 ? &linear
                                                                  : nullptr;
        }
        else
            directPrg = nullptr;
        pMapper = std::move(mapper);

        // Um método herdado sem sobrescrita conserva o tipo de ponteiro a
        // membro de Mapper. Evite despachar essas notificações vazias por ciclo.
        observesCpuReads = !std::is_same_v<decltype(&T::onCpuRead), decltype(&Mapper::onCpuRead)>;
        observesPpuReads = !std::is_same_v<decltype(&T::onPpuRead), decltype(&Mapper::onPpuRead)>;
        observesBackgroundTiles = !std::is_same_v<decltype(&T::onPpuBackgroundTile), decltype(&Mapper::onPpuBackgroundTile)>;
        usesPpuReadContext = !std::is_same_v<decltype(&T::setPpuReadContext), decltype(&Mapper::setPpuReadContext)>;
    }

    bool Cartridge::loadFromBuffer(const std::vector<uint8_t> &buffer, LoadInfo &info)
    {
        if (buffer.size() >= 4 && std::memcmp(buffer.data(), "UNIF", 4) == 0)
        {
            std::vector<uint8_t> normalized;
            if (!decodeSachenUNIF(buffer, normalized, info.unifError, &info.unif))
            {
                info.mapper = info.unif.mapper;
                std::cerr << "Error: " << info.unifError << std::endl;
                return false;
            }
            // This Sachen dump switches CHR by writing to $8000, where the
            // PRG byte masks the desired bank if CNROM bus conflicts are used.
            // UNIF's NES-CNROM board name does not describe this distinction.
            if (normalized[6] >> 4 == 3 && calculateRomHash(normalized) == "D04A40E6")
                normalized[8] = 0x10; // NES 2.0 mapper 3, no bus conflicts.
            // Hash do payload PRG+CHR normalizado, independente dos metadados UNIF.
            if (!loadFromBuffer(normalized, info))
                return false;
            region = info.unif.region;
            romHash = calculateRomHash(normalized);
            return true;
        }
        struct Header
        {
            char name[4];
            uint8_t prg_chunks;
            uint8_t chr_chunks;
            uint8_t mapper1;
            uint8_t mapper2;
            uint8_t prg_ram_size;
            uint8_t tv_system1;
            uint8_t tv_system2;
            char unused[5];
        } header;

        if (buffer.size() < sizeof(Header))
        {
            std::cerr << "Error: ROM too small (" << buffer.size() << " bytes)." << std::endl;
            return false;
        }
        std::memcpy(&header, buffer.data(), sizeof(Header));

        if (std::memcmp(header.name, "NES\x1a", 4) != 0)
        {
            std::cerr << "Error: Invalid iNES header (missing 'NES\\x1A' magic)." << std::endl;
            return false;
        }

        size_t offset = sizeof(Header);
        if (header.mapper1 & 0x04)
            offset += 512;

        if (header.mapper1 & 0x08)
            mirror = MirrorMode::FOUR_SCREEN;
        else
            mirror =
                (header.mapper1 & 0x01) ? MirrorMode::VERTICAL : MirrorMode::HORIZONTAL;

        const bool isNes2Header = (header.mapper2 & 0x0C) == 0x08;
        if (isNes2Header)
        {
            constexpr RomRegion timing[] = {RomRegion::Ntsc, RomRegion::Pal, RomRegion::Multi, RomRegion::Dendy};
            region = timing[buffer[12] & 3];
        }
        else if (header.tv_system1 <= 1 && !(header.tv_system2 & 0xCC) &&
                 std::all_of(buffer.begin() + 11, buffer.begin() + 16, [](uint8_t b)
                             { return b == 0; }))
        {
            // iNES: byte 9 e extensão opcional do byte 10. Ignore cabeçalhos com lixo no padding.
            const unsigned tv = header.tv_system2 & 3;
            region = (tv & 1) ? RomRegion::Multi : (header.tv_system1 || tv == 2) ? RomRegion::Pal
                                                                                  : RomRegion::Ntsc;
        }
        const uint8_t submapper = isNes2Header ? header.prg_ram_size >> 4 : 0;
        mapperID = (header.mapper2 & 0xF0) | (header.mapper1 >> 4);
        if (isNes2Header)
            mapperID |= uint16_t(header.prg_ram_size & 0x0F) << 8;

        // BB Car's original dump uses mapper 7 only to encode single-screen
        // mirroring. Its hardware is fixed PRG + CHR-ROM, not an AxROM latch.
        // https://cah4e3.shedevr.org.ru/dumping_2006.php
        // Limit this compatibility correction to the exact legacy payload.
        if (mapperID == 7 && !isNes2Header && header.prg_chunks == 2 &&
            header.chr_chunks == 1 && !(header.mapper1 & 0x0E) &&
            buffer.size() == 16 + 32768 + 8192 &&
            calculateRomHash(buffer) == "7F9C1DEC")
        {
            mapperID = 0;
            mirror = MirrorMode::ONESCREEN_LO;
            std::cout << "Cartridge: corrected legacy BB Car mapper 7 to fixed NROM "
                         "with single-screen mirroring (CRC 7F9C1DEC)."
                      << std::endl;
        }

        // Death Race (AGCI-50282) foi distribuído com cabeçalho Color Dreams.
        // Limita a correção ao dump iNES conhecido, sem alterar o arquivo.
        if (mapperID == 11 && !isNes2Header && header.mapper1 == 0xB1 &&
            header.prg_chunks == 4 && header.chr_chunks == 8 && buffer.size() == offset + 131072 &&
            calculateRomHash(buffer) == "5CAA3E61")
        {
            mapperID = 144;
            std::cout << "Cartridge: corrected Death Race mapper 11 to 144 (CRC 5CAA3E61)." << std::endl;
        }

        // This legacy SF II dump incorrectly declares mapper 187. Identify the
        // exact payload instead of changing the behavior of real mapper 187 ROMs.
        if (mapperID == 187 && header.prg_chunks == 8 && header.chr_chunks == 16 &&
            (header.mapper2 & 0x0C) != 0x08 && !(header.mapper1 & 0x04) &&
            calculateRomHash(buffer) == "96CE586E")
        {
            mapperID = 189;
            std::cout << "Cartridge: corrected legacy mapper 187 to 189 (CRC 96CE586E)."
                      << std::endl;
        }

        // GoodNES Mortal Kombat 2 declares 210, but this exact payload uses
        // J.Y. mapper 90 (Mesen's ROM database, CRC over PRG + CHR).
        if (mapperID == 210 && !isNes2Header && header.prg_chunks == 8 &&
            header.chr_chunks == 32 && !(header.mapper1 & 0x0E) &&
            calculateRomHash(buffer) == "60BFEB0C")
        {
            mapperID = 90;
            std::cout << "Cartridge: corrected Mortal Kombat 2 mapper 210 to 90 (CRC 60BFEB0C)." << std::endl;
        }

        // Some old iNES headers set bit 0 even on unrelated home-console boards.
        // Only recognize that flag on boards actually used by the Vs. System.
        const bool vsBoard = mapperID <= 2 || mapperID == 4 || mapperID == 67 ||
                             mapperID == 75 || mapperID == 99 || mapperID == 151 || mapperID == 206;
        const bool vsFlag = (header.mapper2 & 3) == 1 && (isNes2Header || vsBoard);
        bool isVs = vsFlag || mapperID == 99;
        if (!isNes2Header && vsBoard)
        {
            romHash = calculateRomHash(buffer);
            // Legacy headers sometimes describe a different daughterboard.
            const auto identifyVs = [&](uint16_t board)
            {
                mapperID = board;
                isVs = true;
            };
            if (romHash == "FFBEF374" || romHash == "8C0C2DF5")
                identifyVs(2);
            else if (romHash == "98E3C75A" || romHash == "7CFF0F84" ||
                     (vsFlag && mapperID == 0 && header.chr_chunks == 2))
                identifyVs(99);
            else if (romHash == "52C501D0" || romHash == "E45485A5" || romHash == "12012CD9" ||
                     romHash == "8337E123" || romHash == "832CF592" || romHash == "866F145C" ||
                     romHash == "21A653C7" || (vsFlag && mapperID == 4))
                identifyVs(206);
            else if (mapperID == 151 || romHash == "74F713B4" || romHash == "EE8AF512")
                identifyVs(75);
            else if (romHash == "2B85420E")
                identifyVs(1);
            else if (romHash == "2019FE65")
                identifyVs(67);
        }
        if (isVs)
        {
            if (romHash.empty())
                romHash = calculateRomHash(buffer);
            const uint8_t model = isNes2Header && vsFlag ? uint8_t(header.unused[2]) : 0;
            const uint8_t device = isNes2Header ? header.unused[4] & 63 : 0;
            vs = std::make_unique<VsSystem>(romHash, isNes2Header && vsFlag, model, device, mapperID != 99);
            if (vs->hardware > 4 || vs->ppu > 12)
            {
                std::cerr << "Unsupported Vs. hardware or PPU." << std::endl;
                return false;
            }
            // The cabinet owns the four nametables. Disable mapper-controlled mirroring.
            if (mapperID != 99)
                mirror = MirrorMode::VERTICAL;
        }

        // Registra o mapper efetivo após as correções por CRC, antes de validar a placa.
        info.mapper = mapperID;
        if (isNes2Header)
            info.submapper = submapper;

        // UxROM: conflitos no iNES/submapper 0 e no submapper 2; nunca no 1.
        mapper2BusConflicts = !isNes2Header || submapper != 1;
        mapper3BusConflicts = !isNes2Header || submapper != 1;
        // Hayauchi Super Igo: NES 2.0 declara 2 KiB de PRG-RAM volátil.
        const uint32_t mapper3RamSize = isNes2Header && header.tv_system2 == 5 ? 2048 : 0;
        // AxROM: iNES e submappers 0/1 não aplicam conflitos (ANROM).
        // Somente NES 2.0 submapper 2 declara conflitos AND (AMROM/AOROM).
        mapper7BusConflicts = isNes2Header && (header.prg_ram_size >> 4) == 2;
        Mapper001::Configuration mmc1Config;
        mmc1Config.submapper = submapper;
        mmc1Config.hardwareMirror = mirror;
        if (isNes2Header)
        {
            const auto ramSize = [](uint8_t shift) -> uint32_t
            { return shift ? 64u << shift : 0; };
            mmc1Config.prgRamSize = ramSize(header.tv_system2 & 0x0F); // Byte 10.
            mmc1Config.prgNvRamSize = ramSize(header.tv_system2 >> 4);
        }
        else
        {
            // iNES sem tamanho explícito: mantém a suposição histórica de 8 KiB.
            const uint32_t ram = uint32_t(header.prg_ram_size ? header.prg_ram_size : 1) * 8192;
            mmc1Config.prgRamSize = (header.mapper1 & 2) ? 0 : ram;
            mmc1Config.prgNvRamSize = (header.mapper1 & 2) ? ram : 0;
        }

        if (vs && mapperID == 1)
            mmc1Config.prgRamSize = mmc1Config.prgNvRamSize = 0;
        Mapper004::Configuration mmc3Config;
        mmc3Config.submapper = submapper;
        mmc3Config.prgRamSize = mmc1Config.prgRamSize;
        mmc3Config.prgNvRamSize = mmc1Config.prgNvRamSize;

        Mapper005::Configuration mmc5Config;
        mmc5Config.submapper = submapper;
        if (isNes2Header || header.prg_ram_size != 0)
        {
            mmc5Config.prgRamSize = mmc1Config.prgRamSize;
            mmc5Config.prgNvRamSize = mmc1Config.prgNvRamSize;
        }
        // iNES sem byte 8 explícito conserva o superset histórico de 64 KiB.
        mmc5Config.batteryBackedExRam = (header.mapper1 & 2) || mmc5Config.prgNvRamSize != 0;
        if (mapperID == 5 && !isNes2Header && (header.mapper1 & 2))
        {
            // ETROM: só o primeiro chip é persistente. Sem tamanho iNES,
            // conserva dois chips de 32 KiB e mantém o segundo volátil.
            const uint32_t total = mmc5Config.prgRamSize + mmc5Config.prgNvRamSize;
            mmc5Config.prgNvRamSize = total == 16384 || total == 65536 ? total / 2 : total;
            mmc5Config.prgRamSize = total - mmc5Config.prgNvRamSize;
        }

        // iNES não separa os chips: SOROM/SZROM de 16 KiB têm só o segundo
        // chip (8 KiB) ligado à bateria. NES 2.0 mantém os tamanhos explícitos.
        if (mapperID == 1 && !isNes2Header && mmc1Config.prgNvRamSize == 16384)
        {
            mmc1Config.prgRamSize = 8192;
            mmc1Config.prgNvRamSize = 8192;
        }

        size_t prgSize = size_t(header.prg_chunks) * 16384;
        // Doraemon [hM15][T+Eng1.1_Neokid] declara 12 bancos, mas inclui 16 e um trainer.
        if (mapperID == 15 && !isNes2Header && header.mapper1 == 0xF5 &&
            header.prg_chunks == 12 && !header.chr_chunks && buffer.size() == offset + 16 * 16384 &&
            calculateRomHash(buffer) == "D6E3A5F9")
            prgSize = 16 * 16384;
        size_t chrSize = size_t(header.chr_chunks) * 8192;
        if (isNes2Header &&
            (!decodeRomSize(header.prg_chunks, header.tv_system1 & 0x0F, 16384, prgSize) ||
             !decodeRomSize(header.chr_chunks, header.tv_system1 >> 4, 8192, chrSize)))
        {
            std::cerr << "Error: NES 2.0 ROM size overflows." << std::endl;
            return false;
        }
        // Os demais mappers ainda recebem contagens de oito bits nos construtores.
        const size_t maxPrgBanks = mapperID == 2 ? 256 : 255;
        const size_t prgUnit = mapperID == 99 ? 8192 : 16384;
        if (prgSize == 0 || prgSize % prgUnit != 0 || chrSize % 8192 != 0 ||
            prgSize / 16384 > maxPrgBanks || chrSize / 8192 > 255)
        {
            std::cerr << "Error: Unsupported PRG/CHR ROM size for mapper " << mapperID << "." << std::endl;
            return false;
        }
        prgBanks = static_cast<uint16_t>(prgSize / 16384);
        chrBanks = static_cast<uint16_t>(chrSize / 8192);
        if (mapperID == 99)
        {
            // iNES reserva 48 KiB para os cinco bancos de Vs. Gumshoe.
            const bool padded = !isNes2Header && prgSize == 6 * 8192;
            if ((prgSize > 5 * 8192 && !padded) || (chrBanks != 1 && chrBanks != 2) ||
                (header.mapper1 & 6) || submapper != 0 ||
                (isNes2Header && ((header.tv_system2 != 0 && header.tv_system2 != 5) ||
                                  header.unused[0] || (header.unused[3] & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 99 memory/submapper configuration." << std::endl;
                return false;
            }
            mirror = MirrorMode::FOUR_SCREEN;
        }
        if (vs && mapperID != 99)
        {
            const bool daughter = mapperID == 67 || mapperID == 75 || mapperID == 206;
            if ((!daughter && mapperID > 2) || (header.mapper1 & 6) ||
                (isNes2Header && header.tv_system2 != 0 && header.tv_system2 != 5) ||
                (mapperID == 0 && (prgBanks > 2 || chrBanks > 1)) ||
                (mapperID == 1 && submapper != 0) ||
                (daughter && (submapper || !chrBanks || prgBanks < 2 || prgBanks > (mapperID == 67 ? 16 : 8) ||
                              chrBanks > (mapperID == 206 ? 8 : 16) || (prgBanks & (prgBanks - 1)) ||
                              (chrBanks & (chrBanks - 1)) || (isNes2Header && header.unused[0]))))
            {
                std::cerr << "Unsupported Vs. daughterboard configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 17)
        {
            // Alguns dumps iNES marcam bateria, mas a WRAM da Super Magic Card é volátil.
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if (!Mapper017::supports(prgBanks, chrBanks, mirror, submapper) ||
                (isNes2Header && ((header.mapper1 & 2) || mmc1Config.prgNvRamSize ||
                                  (mmc1Config.prgRamSize && mmc1Config.prgRamSize != 8192 &&
                                   mmc1Config.prgRamSize != 32768) ||
                                  (chrRam && (chrBanks || chrRam != 7)) || (header.unused[3] & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 17 configuration." << std::endl;
                return false;
            }
        }
        uint32_t bandaiEeprom = 0;
        if (mapperID == 16)
        {
            const bool battery = (header.mapper1 & 2) != 0;
            bandaiEeprom = isNes2Header ? mmc1Config.prgNvRamSize : (battery ? 256 : 0);
            if ((submapper != 0 && submapper != 1 && submapper != 4 && submapper != 5) ||
                prgBanks > 16 || (prgBanks & (prgBanks - 1)) || !chrBanks || chrBanks > 32 ||
                (chrBanks & (chrBanks - 1)) || (header.mapper1 & 0x0c) ||
                (isNes2Header && (mmc1Config.prgRamSize || header.unused[0] || (header.unused[3] & 3) ||
                                  battery != (bandaiEeprom != 0) || (submapper == 4 && bandaiEeprom) ||
                                  (submapper == 1 ? bandaiEeprom != 128 : bandaiEeprom && bandaiEeprom != 256))))
            {
                std::cerr << "Error: Unsupported Bandai FCG memory/submapper configuration." << std::endl;
                return false;
            }
            // Traduções iNES identificadas pelo CRC de PRG+CHR. Os cabeçalhos antigos
            // não distinguem as duas EEPROMs e alguns omitem o bit de bateria.
            if (!isNes2Header && buffer.size() == offset + prgSize + chrSize)
            {
                const auto hash = calculateRomHash(buffer);
                if (hash == "27B9CBAB" || hash == "6B393C12") // DBZ I, Knight Gundam
                    bandaiEeprom = 128;
                else if (hash == "74FD3122" || hash == "A276D064") // DBZ II, DBZ Gaiden
                    bandaiEeprom = 256;
            }
        }
        if (mapperID == 23 || mapperID == 27)
        {
            const uint32_t ram = mmc1Config.prgRamSize, nvram = mmc1Config.prgNvRamSize;
            const auto powerOfTwo = [](size_t n)
            { return n && !(n & (n - 1)); };
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if ((mapperID == 27 ? submapper != 0 : submapper > 3) || prgBanks > 16 || !powerOfTwo(prgBanks) ||
                chrBanks > (submapper == 3 ? 32 : 64) || (chrBanks && !powerOfTwo(chrBanks)) ||
                mirror == MirrorMode::FOUR_SCREEN || (header.mapper1 & 4) ||
                (isNes2Header && ((ram && nvram) ||
                                  (ram && ram != 2048 && ram != 8192) || (nvram && nvram != 2048 && nvram != 8192) ||
                                  (submapper == 3 && (ram || nvram)) || chrRam != (chrBanks ? 0 : 7) ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Mapper " << mapperID << " memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 64)
        {
            if (submapper || !prgBanks || prgBanks > 16 || (prgBanks & (prgBanks - 1)) ||
                !chrBanks || chrBanks > 32 || (chrBanks & (chrBanks - 1)) || (header.mapper1 & 0x0e) ||
                (isNes2Header && (header.tv_system2 || header.unused[0] || (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported RAMBO-1 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 68)
        {
            const uint32_t ram = mmc1Config.prgRamSize, nvram = mmc1Config.prgNvRamSize;
            if (submapper > 1 || prgBanks > (submapper == 1 ? 8 : 16) || (prgBanks & (prgBanks - 1)) ||
                !chrBanks || chrBanks > 32 || (chrBanks & (chrBanks - 1)) ||
                mirror == MirrorMode::FOUR_SCREEN || (header.mapper1 & 4) ||
                (ram && nvram) || (ram && ram != 8192) || (nvram && nvram != 8192) ||
                (isNes2Header && (((header.mapper1 & 2) != 0) != (nvram != 0) || header.unused[0] != 0 ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Sunsoft-4 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 69)
        {
            const uint32_t ram = mmc1Config.prgRamSize, nvram = mmc1Config.prgNvRamSize;
            const auto powerOfTwo = [](size_t n)
            { return n && !(n & (n - 1)); };
            if (prgBanks > 32 || !powerOfTwo(prgBanks) || chrBanks > 32 ||
                (chrBanks && !powerOfTwo(chrBanks)) || mirror == MirrorMode::FOUR_SCREEN ||
                (ram && nvram) || (ram && ram != 8192) || (nvram && nvram != 8192) ||
                (header.mapper1 & 4) || (isNes2Header && (submapper || static_cast<uint8_t>(header.unused[0]) != (chrBanks ? 0 : 7) || (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 69 memory configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 1)
        {
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if (!Mapper001::supports(prgBanks, chrBanks, mmc1Config) ||
                (isNes2Header && chrRam != (chrBanks == 0 ? 7 : 0)) ||
                ((header.mapper1 & 4) && mmc1Config.prgRamSize + mmc1Config.prgNvRamSize == 0))
            {
                std::cerr << "Error: Unsupported MMC1 memory/submapper configuration (submapper "
                          << unsigned(submapper) << ")." << std::endl;
                return false;
            }
        }
        if (mapperID == 2)
        {
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]); // Byte 11 NES 2.0.
            if ((prgBanks & (prgBanks - 1)) != 0 || chrBanks > 1 ||
                mirror == MirrorMode::FOUR_SCREEN || (isNes2Header && (submapper > 2 || (!vs && header.tv_system2 != 0) || chrRam != (chrBanks == 0 ? 7 : 0))))
            {
                std::cerr << "Error: Unsupported Mapper 2 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 3)
        {
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if (!Mapper003::supports(prgBanks, chrBanks, mirror, mapper3RamSize) ||
                (header.mapper1 & 2) || // Não há suporte a NVRAM nesta placa.
                ((header.mapper1 & 4) && mapper3RamSize == 0) ||
                (isNes2Header && (submapper > 2 ||
                                  (header.tv_system2 != 0 && header.tv_system2 != 5) ||
                                  chrRam != (chrBanks == 0 ? 7 : 0) ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3) != 0)) ||
                (!isNes2Header && header.prg_ram_size != 0))
            {
                std::cerr << "Error: Unsupported Mapper 3 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 7)
        {
            // AxROM não possui PRG-RAM, CHR-ROM, NVRAM ou RAM four-screen.
            // No iNES, o byte 8 é ambíguo e não seleciona um submapper.
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if (!Mapper007::supports(prgBanks, chrBanks, mirror) ||
                (header.mapper1 & 6) || // Bateria e trainer exigiriam memória ausente.
                (isNes2Header && (submapper > 2 || header.tv_system2 != 0 || chrRam != 7 ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3) != 0)))
            {
                std::cerr << "Error: Unsupported Mapper 7 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        Mapper009::Configuration latchConfig;
        if (mapperID == 9 || mapperID == 10)
        {
            // FxROM tem 8 KiB de RAM. PxROM só usa RAM externa declarada explicitamente.
            const bool mmc4 = mapperID == 10;
            const bool battery = (header.mapper1 & 2) != 0;
            if (mmc4 || isNes2Header || battery || header.prg_ram_size)
                latchConfig = {mmc1Config.prgRamSize, mmc1Config.prgNvRamSize};

            // A tradução de Famicom Wars 0.99 omite a bateria. Só corrigir este payload iNES.
            if (mmc4 && !isNes2Header && !battery && !(header.mapper1 & 4) && prgBanks == 8 && chrBanks == 16 &&
                latchConfig.prgRamSize == 8192 && buffer.size() == offset + prgSize + chrSize &&
                calculateRomHash(buffer) == "324EDB22")
                latchConfig = {0, 8192};

            const bool supported = mmc4 ? Mapper010::supports(prgBanks, chrBanks, mirror, latchConfig)
                                        : Mapper009::supports(prgBanks, chrBanks, mirror, latchConfig);
            if (!supported || (!mmc4 && (header.mapper1 & 4)) ||
                (isNes2Header && (submapper || header.unused[0] || (header.unused[3] & 3) ||
                                  (battery && !latchConfig.prgNvRamSize) ||
                                  (mmc4 && !battery && latchConfig.prgNvRamSize))))
            {
                std::cerr << "Error: Unsupported Mapper " << mapperID << " memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 11 || mapperID == 144)
        {
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if (!Mapper011::supports(prgBanks, chrBanks, mirror) || (header.mapper1 & 6) ||
                (mapperID == 144 && !chrBanks) ||
                (isNes2Header && (submapper != 0 || header.tv_system2 != 0 ||
                                  chrRam != (chrBanks == 0 ? 7 : 0) ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3) != 0)))
            {
                std::cerr << "Error: Unsupported Mapper " << mapperID << " memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 83)
        {
            const bool largeChr = isNes2Header ? submapper == 1 : chrBanks > 32;
            if (!prgBanks || prgBanks > 16 || (prgBanks & (prgBanks - 1)) || !chrBanks ||
                chrBanks > (largeChr ? 64 : 32) || (chrBanks & (chrBanks - 1)) ||
                mirror == MirrorMode::FOUR_SCREEN || (header.mapper1 & 6) ||
                (isNes2Header && (submapper > 1 || header.tv_system2 || header.unused[0] ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 83 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 52)
        {
            const uint32_t ram = isNes2Header ? mmc1Config.prgRamSize + mmc1Config.prgNvRamSize : 8192;
            const bool validPrg = prgBanks && prgBanks <= 64 && !(prgBanks & (prgBanks - 1));
            const bool validChr = chrBanks && chrBanks <= 128 && !(chrBanks & (chrBanks - 1));
            if (!validPrg || !validChr || mirror == MirrorMode::FOUR_SCREEN || (header.mapper1 & 4) ||
                (ram != 0 && ram != 8192) ||
                (isNes2Header && (submapper != 0 || (mmc1Config.prgRamSize && mmc1Config.prgNvRamSize) ||
                                  (((header.mapper1 & 2) != 0) != (mmc1Config.prgNvRamSize != 0)) || header.unused[0] != 0 ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 52 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 91)
        {
            const bool validPrg = prgBanks && prgBanks <= 32 && !(prgBanks & (prgBanks - 1));
            const bool validChr = chrBanks && chrBanks <= 128 && !(chrBanks & (chrBanks - 1));
            if (!validPrg || !validChr || mirror == MirrorMode::FOUR_SCREEN || (header.mapper1 & 6) ||
                (isNes2Header && (submapper != 0 || header.tv_system2 != 0 || header.unused[0] != 0 ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 91 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 210)
        {
            const uint32_t ram = isNes2Header ? mmc1Config.prgRamSize + mmc1Config.prgNvRamSize : ((header.mapper1 & 2) ? 8192 : 0);
            const bool variant175 = submapper == 1 || (submapper == 0 && ram != 0);
            if (!prgBanks || prgBanks > 32 || (prgBanks & (prgBanks - 1)) || !chrBanks || chrBanks > 32 ||
                (chrBanks & (chrBanks - 1)) || mirror == MirrorMode::FOUR_SCREEN || (header.mapper1 & 4) ||
                ram > 8192 || (ram && (ram & (ram - 1))) || (!variant175 && ram) ||
                (isNes2Header && (submapper > 2 || (mmc1Config.prgRamSize && mmc1Config.prgNvRamSize) ||
                                  ((header.mapper1 & 2) != 0) != (mmc1Config.prgNvRamSize != 0) || header.unused[0] != 0 ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 210 memory configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 211)
        {
            const bool validPrg = prgBanks && prgBanks <= 32 && !(prgBanks & (prgBanks - 1));
            const bool validChr = chrBanks && chrBanks <= 64 && !(chrBanks & (chrBanks - 1));
            if (!validPrg || !validChr || mirror == MirrorMode::FOUR_SCREEN || (header.mapper1 & 6) ||
                (isNes2Header && (submapper != 0 || header.tv_system2 != 0 || header.unused[0] != 0 ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3) != 0)))
            {
                std::cerr << "Error: Unsupported Mapper 211 memory configuration." << std::endl;
                return false;
            }
        }
        // iNES não distingue a RAM de trabalho do EEPROM serial das placas CY2000-3.
        const uint32_t ram164 = isNes2Header ? mmc1Config.prgRamSize : 2048;
        if (mapperID == 164 &&
            (!Mapper164::supports(prgBanks, chrBanks, ram164) || (header.mapper1 & 0x0C) ||
             (isNes2Header && (submapper || header.unused[0] != 7 || (header.unused[3] & 3) ||
                               mmc1Config.prgNvRamSize != ((header.mapper1 & 2) ? 512u : 0u)))))
        {
            std::cerr << "Error: Unsupported Mapper 164 memory/submapper configuration." << std::endl;
            return false;
        }
        using Board34 = Mapper034::Board;
        Board34 board34 = Board34::BNROM;
        if (mapperID == 34)
        {
            // NES 2.0: 1 = NINA, 2 = BNROM. Sem indicação, CHR-ROM acima de 8 KiB distingue NINA.
            if (submapper == 1 || (!submapper && chrBanks > 1))
                board34 = Board34::NINA;
            // O trainer de Dragon Ball troca PRG em $8000 e CHR em $7FFE/$7FFF.
            if (!isNes2Header && header.mapper1 == 0x25 && prgBanks == 8 && chrBanks == 4 &&
                calculateRomHash(buffer) == "2B95E895")
                board34 = Board34::DragonBall;
            // Titanic 1912 usa cinco bits de banco sem conflitos e RAM com bateria.
            if (!isNes2Header && header.mapper1 == 0x22 && prgBanks == 64 && !chrBanks &&
                calculateRomHash(buffer) == "54D98B79")
                board34 = Board34::Titanic;

            if (!Mapper034::supports(prgBanks, chrBanks, mirror, board34) ||
                ((header.mapper1 & 2) && board34 != Board34::Titanic) ||
                ((header.mapper1 & 4) && board34 == Board34::BNROM) ||
                (isNes2Header && (submapper > 2 || header.tv_system2 != (board34 == Board34::NINA ? 7 : 0) ||
                                  header.unused[0] != (chrBanks ? 0 : 7) || (header.unused[3] & 3))))
            {
                std::cerr << "Error: Unsupported Mapper 34 configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 15 || mapperID == 51 || mapperID == 58 || mapperID == 202 || mapperID == 212 || mapperID == 228)
        {
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            const bool supported = mapperID == 15    ? Mapper015::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 51  ? Mapper051::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 58  ? Mapper058::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 202 ? Mapper202::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 212 ? Mapper212::supports(prgBanks, chrBanks, mirror)
                                                     : Mapper228::supports(prgBanks, chrBanks, mirror);
            if (!supported || ((mapperID != 15 || isNes2Header) && (header.mapper1 & 6)) ||
                (isNes2Header && (submapper != 0 || header.tv_system2 != 0 ||
                                  chrRam != (chrBanks == 0 ? 7 : 0) ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3) != 0)))
            {
                std::cerr << "Error: Unsupported Mapper " << mapperID << " memory configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 79 || mapperID == 88 || mapperID == 132 || mapperID == 143 || mapperID == 147 || mapperID == 150 || mapperID == 244)
        {
            const bool supported = mapperID == 79    ? Mapper079::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 88  ? Mapper088::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 132 ? Mapper132::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 143 ? Mapper143::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 147 ? Mapper147::supports(prgBanks, chrBanks, mirror)
                                   : mapperID == 150 ? Mapper150::supports(prgBanks, chrBanks, mirror)
                                                     : Mapper244::supports(prgBanks, chrBanks, mirror);
            if (!supported || (header.mapper1 & 6) ||
                (isNes2Header && (submapper || header.tv_system2 || header.unused[0] ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3))))
            {
                std::cerr << "Error: Unsupported Mapper " << mapperID << " board configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 4 || mapperID == 118)
        {
            // Não basta reconhecer o número do mapper: submapper, RAM e
            // dados adicionais do header precisam corresponder à placa emulada.
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if (!Mapper004::supports(prgBanks, chrBanks, mirror, mmc3Config) ||
                (mapperID == 118 && (submapper != 0 || !chrBanks || mirror == MirrorMode::FOUR_SCREEN ||
                                     (isNes2Header && ((header.mapper1 & 2) != 0) != (mmc3Config.prgNvRamSize != 0)))) ||
                (isNes2Header && (chrRam != (chrBanks == 0 ? 7 : 0) ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3) != 0)) ||
                ((header.mapper1 & 4) && mmc3Config.prgRamSize + mmc3Config.prgNvRamSize == 0))
            {
                std::cerr << "Error: Unsupported Mapper " << mapperID << " memory/submapper configuration." << std::endl;
                return false;
            }
        }
        if (mapperID == 5)
        {
            const uint8_t chrRam = static_cast<uint8_t>(header.unused[0]);
            if (!Mapper005::supports(prgBanks, chrBanks, mmc5Config) || mirror == MirrorMode::FOUR_SCREEN ||
                ((header.mapper1 & 4) && mmc5Config.prgRamSize + mmc5Config.prgNvRamSize == 0) ||
                (isNes2Header && (chrRam != (chrBanks == 0 ? 7 : 0) ||
                                  (static_cast<uint8_t>(header.unused[3]) & 3) != 0)))
            {
                std::cerr << "Error: Unsupported MMC5 memory/submapper configuration." << std::endl;
                return false;
            }
        }
        // Os derivados compartilham o construtor MMC3 validado. A placa 187
        // acrescenta uma linha CHR; rejeite headers inválidos antes de construir.
        if (mapperID == 187 || mapperID == 189)
        {
            Mapper004::Configuration derivedConfig;
            derivedConfig.extendedChr = mapperID == 187;
            if (!Mapper004::supports(prgBanks, chrBanks, mirror, derivedConfig))
            {
                std::cerr << "Error: Unsupported memory configuration for mapper " << mapperID << "." << std::endl;
                return false;
            }
        }
        if (offset > buffer.size())
        {
            std::cerr << "Error: Truncated trainer." << std::endl;
            return false;
        }
        // A Super Magic Card carrega PRG e CHR em memória gravável própria.
        if (mapperID == 17)
        {
            if (prgSize + chrSize > buffer.size() - offset)
            {
                std::cerr << "Error: Truncated Mapper 17 image." << std::endl;
                return false;
            }
            std::vector<uint8_t> image(buffer.begin() + offset, buffer.begin() + offset + prgSize + chrSize);
            if (!chrSize)
                image.resize(prgSize + 8192);
            createMapper<Mapper017>(prgBanks, chrBanks, mirror, submapper, std::move(image),
                                    (header.mapper1 & 4) ? buffer.data() + sizeof(Header) : nullptr);
            return true;
        }
        if (prgSize > buffer.size() - offset)
        {
            if (mapperID == 118 || mapperID == 1 || mapperID == 2 || mapperID == 3 || mapperID == 4 || mapperID == 5 || mapperID == 7 || mapperID == 9 || mapperID == 10 ||
                mapperID == 11 || mapperID == 144 || mapperID == 15 || mapperID == 16 || mapperID == 23 || mapperID == 27 || mapperID == 34 || mapperID == 83 || mapperID == 64 || mapperID == 68 || mapperID == 69 || mapperID == 79 || mapperID == 88 || mapperID == 132 || mapperID == 143 || mapperID == 147 || mapperID == 150 || mapperID == 244 || mapperID == 187 || mapperID == 189 || mapperID == 51 || mapperID == 58 || mapperID == 202 || mapperID == 52 || mapperID == 91 || mapperID == 210 || mapperID == 211 || mapperID == 212 || mapperID == 228 || mapperID == 164 || vs || isNes2Header)
            {
                std::cerr << "Error: Truncated PRG ROM." << std::endl;
                return false;
            }
            size_t available = (buffer.size() > offset) ? buffer.size() - offset : 0;
            size_t fitBanks = available / 16384;
            if (fitBanks == 0)
            {
                std::cerr << "Error: PRG data exceeds file size (PRG banks=" << (int)prgBanks
                          << ", file=" << buffer.size() << " bytes)." << std::endl;
                return false;
            }
            std::cerr << "Warning: header declares " << (int)prgBanks << " PRG banks but file only has "
                      << fitBanks << "; using " << fitBanks << "." << std::endl;
            prgBanks = static_cast<decltype(prgBanks)>(fitBanks);
            prgSize = fitBanks * 16384;
        }

        std::vector<uint8_t> prgData(prgSize);
        std::memcpy(prgData.data(), buffer.data() + offset, prgSize);
        // Dragon Quest IV (Unl): no reset, $F460 chama $C78D, que substitui
        // A=1 pelo byte ainda não inicializado de $6033. Com banco 0, $B268
        // aponta para dados. Entrar em $C790 preserva A só nessa chamada.
        if (mapperID == 4 && !isNes2Header && header.mapper1 == 0x42 && header.mapper2 == 0 &&
            prgBanks == 16 && !chrBanks && buffer.size() == offset + prgSize &&
            romHash == "D78638EC" && prgData[0x3F461] == 0x8D)
            prgData[0x3F461] = 0x90;
        prgROM = std::make_unique<PRGROM>(std::move(prgData));
        offset += prgSize;

        if (chrBanks == 0)
        {
            std::vector<uint8_t> chrData(8192);
            chrROM = std::make_unique<CHRROM>(std::move(chrData));
        }
        else
        {
            if (chrSize > buffer.size() - offset)
            {
                if (mapperID == 118 || mapperID == 1 || mapperID == 2 || mapperID == 3 || mapperID == 4 || mapperID == 5 || mapperID == 9 || mapperID == 10 ||
                    mapperID == 11 || mapperID == 144 || mapperID == 15 || mapperID == 16 || mapperID == 23 || mapperID == 27 || mapperID == 34 || mapperID == 83 || mapperID == 64 || mapperID == 68 || mapperID == 69 || mapperID == 79 || mapperID == 88 || mapperID == 132 || mapperID == 143 || mapperID == 147 || mapperID == 150 || mapperID == 244 || mapperID == 187 || mapperID == 189 || mapperID == 51 || mapperID == 58 || mapperID == 202 || mapperID == 52 || mapperID == 91 || mapperID == 210 || mapperID == 211 || mapperID == 212 || mapperID == 228 || mapperID == 164 || vs || isNes2Header)
                {
                    std::cerr << "Error: Truncated CHR ROM." << std::endl;
                    return false;
                }
                size_t available = (buffer.size() > offset) ? buffer.size() - offset : 0;
                size_t fitBanks = available / 8192;
                if (fitBanks == 0)
                {
                    std::cerr << "Error: CHR data exceeds file size (CHR banks=" << (int)chrBanks
                              << ", file=" << buffer.size() << " bytes)." << std::endl;
                    return false;
                }
                std::cerr << "Warning: header declares " << (int)chrBanks << " CHR banks but file only has "
                          << fitBanks << "; using " << fitBanks << "." << std::endl;
                chrBanks = static_cast<decltype(chrBanks)>(fitBanks);
                chrSize = fitBanks * 8192;
            }
            std::vector<uint8_t> chrData(chrSize);
            std::memcpy(chrData.data(), buffer.data() + offset, chrSize);
            // The legacy Mario 7-in-1 dump was read with CHR A18/A19
            // exchanged. Normalize only this exact image, keeping the original
            // payload hash for saves and cheats. See NESdev mapper 52 notes:
            // https://forums.nesdev.org/viewtopic.php?p=89396
            if (mapperID == 52 && !isNes2Header && prgBanks == 64 && chrBanks == 128 &&
                !(header.mapper1 & 0x0C) && calculateRomHash(buffer) == "68FE207F")
            {
                constexpr size_t chunk = 0x20000;
                for (unsigned bank = 0; bank < 8; ++bank)
                {
                    const unsigned swapped = (bank & 1) | ((bank & 2) << 1) | ((bank & 4) >> 1);
                    if (bank < swapped)
                        std::swap_ranges(chrData.begin() + bank * chunk, chrData.begin() + (bank + 1) * chunk,
                                         chrData.begin() + swapped * chunk);
                }
                std::cout << "Cartridge: corrected legacy Mario 7-in-1 CHR bank order (CRC 68FE207F)." << std::endl;
            }
            chrROM = std::make_unique<CHRROM>(std::move(chrData));
        }

        switch (mapperID)
        {
        case 0:
            createMapper<Mapper000>(prgBanks, chrBanks);
            break;
        case 1:
            createMapper<Mapper001>(prgBanks, chrBanks, mmc1Config);
            if (header.mapper1 & 4)
            {
                for (uint16_t index = 0; index < 512; ++index)
                    cpuWrite(0x7000 + index, buffer[sizeof(Header) + index], 0);
            }
            break;
        case 2:
            createMapper<Mapper002>(prgBanks, chrBanks, mirror);
            break;
        case 3:
            createMapper<Mapper003>(prgBanks, chrBanks, mirror, mapper3RamSize);
            if (header.mapper1 & 4)
            {
                for (uint16_t index = 0; index < 512; ++index)
                    cpuWrite(0x7000 + index, buffer[sizeof(Header) + index], 0);
            }
            break;
        case 4:
        case 118:
            if (mapperID == 118)
                createMapper<Mapper118>(prgBanks, chrBanks, mirror, mmc3Config);
            else
                createMapper<Mapper004>(prgBanks, chrBanks, mirror, mmc3Config);
            if (header.mapper1 & 4)
                std::static_pointer_cast<Mapper004>(pMapper)->loadTrainer(buffer.data() + sizeof(Header));
            break;
        case 5:
            createMapper<Mapper005>(prgBanks, chrBanks, mmc5Config);
            if (header.mapper1 & 4)
                std::static_pointer_cast<Mapper005>(pMapper)->loadTrainer(buffer.data() + sizeof(Header));
            break;
        case 7:
            createMapper<Mapper007>(prgBanks, chrBanks, mirror);
            break;
        case 9:
            createMapper<Mapper009>(prgBanks, chrBanks, mirror, latchConfig);
            break;
        case 10:
            createMapper<Mapper010>(prgBanks, chrBanks, mirror, latchConfig);
            if (header.mapper1 & 4)
                for (uint16_t index = 0; index < 512; ++index)
                    cpuWrite(0x7000 + index, buffer[sizeof(Header) + index], 0);
            break;
        case 11:
        case 144:
            createMapper<Mapper011>(prgBanks, chrBanks, mirror);
            break;
        case 15:
        {
            // Hacks de mapper 15 usam RAM em $6000 e CHR sem proteção.
            // Pokémon Gold omite os indicadores de RAM no cabeçalho iNES.
            using Board = Mapper015::Board;
            const bool trainer = (header.mapper1 & 4) != 0;
            Board board = (header.mapper1 & 2) ? Board::Battery : trainer ? Board::Ram
                                                                          : Board::Original;
            if (!isNes2Header && prgBanks == 64)
            {
                romHash = calculateRomHash(buffer);
                if (romHash == "7D60E97F" && board == Board::Original)
                    board = Board::Ram;
                else if (romHash == "ABE469AD" && board == Board::Battery)
                    board = Board::PhantasyStar2;
            }
            createMapper<Mapper015>(prgBanks, chrBanks, mirror, board);
            if (trainer)
                for (uint16_t index = 0; index < 512; ++index)
                    cpuWrite(0x7000 + index, buffer[sizeof(Header) + index], 0);
            break;
        }
        case 16:
            createMapper<Mapper016>(prgBanks, chrBanks, mirror, submapper, bandaiEeprom);
            break;
        case 23:
            createMapper<Mapper023>(prgBanks, chrBanks, mirror, submapper,
                                    static_cast<uint16_t>(isNes2Header ? mmc1Config.prgRamSize + mmc1Config.prgNvRamSize : 8192),
                                    isNes2Header ? mmc1Config.prgNvRamSize != 0 : (header.mapper1 & 2) != 0);
            break;
        case 27:
            // World Hero's VRC4 wiring connects CPU A0/A1 directly.
            createMapper<Mapper023>(prgBanks, chrBanks, mirror, 1,
                                    static_cast<uint16_t>(isNes2Header ? mmc1Config.prgRamSize + mmc1Config.prgNvRamSize : 8192),
                                    isNes2Header ? mmc1Config.prgNvRamSize != 0 : (header.mapper1 & 2) != 0);
            break;
        case 40:
            createMapper<Mapper040>(prgBanks, chrBanks);
            break;
        case 66:
            createMapper<Mapper066>(prgBanks, chrBanks, mirror);
            break;
        case 64:
            createMapper<Mapper064>(prgBanks, chrBanks, mirror);
            break;
        case 68:
            createMapper<Mapper068>(prgBanks, chrBanks, mirror, mmc1Config.prgRamSize + mmc1Config.prgNvRamSize,
                                    mmc1Config.prgNvRamSize != 0, submapper == 1);
            break;
        case 69:
            createMapper<Mapper069>(prgBanks, chrBanks,
                                    mmc1Config.prgRamSize || mmc1Config.prgNvRamSize,
                                    mmc1Config.prgNvRamSize != 0, mirror);
            break;
        case 71:
            createMapper<Mapper071>(
                prgBanks, chrBanks, mirror,
                isNes2Header ? header.prg_ram_size >> 4 : 0, !isNes2Header);
            break;
        case 90:
            createMapper<Mapper090>(prgBanks, chrBanks);
            break;
        case 52:
        {
            const uint32_t ram = isNes2Header ? mmc1Config.prgRamSize + mmc1Config.prgNvRamSize : 8192;
            createMapper<Mapper052>(prgBanks, chrBanks, mirror, ram, (header.mapper1 & 2) != 0);
            break;
        }
        case 88:
            createMapper<Mapper088>(prgBanks, chrBanks, mirror);
            break;
        case 91:
            createMapper<Mapper091>(prgBanks, chrBanks, mirror);
            break;
        case 67:
        case 75:
        case 206:
            if (!vs)
            {
                info.missingMapper = true;
                return false;
            }
            createMapper<VsBoard>(mapperID, prgBanks, chrBanks);
            break;
        case 99:
        {
            // Dumps legados de apenas um lado do Vs. DualSystem.
            auto peer = Mapper099::Peer::None;
            if (!isNes2Header && prgSize == 32768 && buffer.size() == 16 + prgSize + chrSize)
            {
                if (chrBanks == 2 && romHash == "D699AE69")
                    peer = Mapper099::Peer::BalloonFight;
                else if (chrBanks == 1 && romHash == "F11649E5")
                    peer = Mapper099::Peer::Baseball;
            }
            createMapper<Mapper099>(static_cast<uint16_t>(std::min<size_t>(5, prgSize / 8192)),
                                    chrBanks, !isNes2Header || vsFlag || header.tv_system2 == 5, peer);
            break;
        }
        case 210:
        {
            const uint32_t ram = isNes2Header ? mmc1Config.prgRamSize + mmc1Config.prgNvRamSize : ((header.mapper1 & 2) ? 8192 : 0);
            const bool variant175 = submapper == 1 || (submapper == 0 && ram != 0);
            createMapper<Mapper210>(prgBanks, chrBanks, mirror, variant175, ram, (header.mapper1 & 2) != 0);
            break;
        }
        case 211:
            createMapper<Mapper211>(prgBanks, chrBanks);
            break;
        case 83:
            createMapper<Mapper083>(prgBanks, chrBanks, isNes2Header ? submapper == 1 : chrBanks > 32, mirror);
            break;
        case 34:
            mapper34BusConflicts = board34 == Board34::BNROM;
            createMapper<Mapper034>(prgBanks, chrBanks, mirror, board34);
            if (header.mapper1 & 4)
                for (uint16_t i = 0; i < 512; ++i)
                    cpuWrite(0x7000 + i, buffer[sizeof(Header) + i], 0);
            break;
        case 79:
            createMapper<Mapper079>(prgBanks, chrBanks, mirror);
            break;
        case 132:
            createMapper<Mapper132>(prgBanks, chrBanks, mirror);
            break;
        case 143:
            createMapper<Mapper143>(prgBanks, chrBanks, mirror);
            break;
        case 147:
            createMapper<Mapper147>(prgBanks, chrBanks, mirror);
            break;
        case 150:
            createMapper<Mapper150>(prgBanks, chrBanks, mirror);
            break;
        case 187:
            createMapper<Mapper187>(prgBanks, chrBanks, mirror);
            break;
        case 189:
            createMapper<Mapper189>(prgBanks, chrBanks, mirror);
            break;
        case 164:
            createMapper<Mapper164>(prgBanks, chrBanks, ram164, !isNes2Header || (header.mapper1 & 2));
            break;
        case 244:
            createMapper<Mapper244>(prgBanks, chrBanks, mirror);
            break;
        case 228:
            createMapper<Mapper228>(prgBanks, chrBanks, mirror);
            break;
        case 212:
            createMapper<Mapper212>(prgBanks, chrBanks, mirror);
            break;
        case 51:
            createMapper<Mapper051>(prgBanks, chrBanks, mirror);
            break;
        case 58:
            createMapper<Mapper058>(prgBanks, chrBanks, mirror);
            break;
        case 202:
            createMapper<Mapper202>(prgBanks, chrBanks, mirror);
            break;
        default:
            info.missingMapper = true;
            std::cerr << "Error: Mapper " << (int)mapperID << " is not supported yet."
                      << std::endl;
            return false;
        }

        return true;
    }

    bool Cartridge::readMappedCpu(uint16_t addr, uint8_t &data, bool readOnly) const
    {
        uint32_t mapped_addr = 0;
        if (vs && addr >= 0x4020 && addr < 0x8000 && vs->cpuRead(addr, data, readOnly))
            return true;
        if (pMapper && (readOnly ? pMapper->cpuMapPeek(addr, mapped_addr, data)
                                 : pMapper->cpuMapRead(addr, mapped_addr, data)))
        {
            if (mapped_addr == 0xFFFFFFFF)
                return true; // Dado já preenchido pelo Mapper (ex: PRG RAM)

            data = prgROM->read(mapped_addr);
            return true;
        }
        return false;
    }

    bool Cartridge::cpuWrite(uint16_t addr, uint8_t data, uint32_t systemClockCounter,
                             std::optional<uint32_t> cpuCycleCounter)
    {
        uint32_t mapped_addr = 0;
        if (vs && addr >= 0x4020 && addr < 0x8000 && vs->cpuWrite(addr, data))
            return true;
        if (pMapper)
        {
            // Simulação de conflitos de barramento (Bus Conflicts) em mappers discretos.
            // No NES real, a ROM não é desabilitada durante a escrita, fazendo com que o valor
            // escrito seja o AND lógico entre o valor da CPU e o valor armazenado na ROM naquele endereço.
            if (addr >= 0x8000 && addr <= 0xFFFF)
            {
                if ((mapperID == 2 && mapper2BusConflicts) || (mapperID == 3 && mapper3BusConflicts) ||
                    (mapperID == 7 && mapper7BusConflicts) || mapperID == 11 || mapperID == 144 || mapperID == 66 ||
                    (mapperID == 34 && mapper34BusConflicts) ||
                    (mapperID == 147 && (addr & 0x4103) == 0x4102))
                {
                    uint32_t read_mapped_addr = 0;
                    uint8_t dummy_data = 0;
                    if (pMapper->cpuMapRead(addr, read_mapped_addr, dummy_data))
                    {
                        if (read_mapped_addr != 0xFFFFFFFF && read_mapped_addr < prgROM->size())
                        {
                            // AGCI-50282: a ROM sempre vence em D0. D1-D7 continuam em AND.
                            if (mapperID == 144)
                                data |= 1;
                            data &= prgROM->read(read_mapped_addr);
                        }
                    }
                }
            }

            const uint32_t mapperClock = mapperID == 1 && cpuCycleCounter ? *cpuCycleCounter : systemClockCounter;
            if (pMapper->cpuMapWrite(addr, mapped_addr, data, mapperClock))
            {
                if (mapped_addr == 0xFFFFFFFF)
                    return true; // Escrita tratada internamente pelo Mapper

                return true;
            }
        }
        return false;
    }

    bool Cartridge::ppuRead(uint16_t addr, uint8_t &data, uint32_t systemClockCounter,
                            PpuReadContext context) const
    {
        uint32_t mapped_addr = 0;
        if (vs && vs->mapsVram(addr))
        {
            data = vs->vram[addr & 0x7FF];
            return true;
        }
        if (!pMapper)
            return false;
        if (usesPpuReadContext)
            pMapper->setPpuReadContext(context);
        const bool handled = pMapper->ppuMapRead(addr, mapped_addr, data, systemClockCounter);
        if (usesPpuReadContext)
            pMapper->setPpuReadContext(PpuReadContext::Cpu);
        if (handled)
        {
            if (mapped_addr == 0xFFFFFFFF)
                return true;

            if (chrROM)
            {
                data = chrROM->read(mapped_addr);
                return true;
            }
        }
        return false;
    }

    bool Cartridge::ppuPeek(uint16_t addr, uint8_t &data, uint32_t systemClockCounter,
                            PpuReadContext context) const
    {
        uint32_t mapped_addr = 0;
        if (vs && vs->mapsVram(addr))
        {
            data = vs->vram[addr & 0x7FF];
            return true;
        }
        if (!pMapper || !pMapper->ppuMapPeek(addr, mapped_addr, data, systemClockCounter, context))
            return false;
        if (mapped_addr == 0xFFFFFFFF)
            return true;
        if (!chrROM)
            return false;
        data = chrROM->read(mapped_addr);
        return true;
    }

    bool Cartridge::ppuReadSprite(uint16_t addr, uint8_t &data, uint32_t systemClockCounter) const
    {
        return ppuRead(addr, data, systemClockCounter, PpuReadContext::Sprite);
    }

    void Cartridge::ppuScanlineStart()
    {
        if (pMapper)
            pMapper->onPpuScanlineStart();
    }

    bool Cartridge::ppuWrite(uint16_t addr, uint8_t data, uint32_t systemClockCounter)
    {
        uint32_t mapped_addr = 0;
        if (vs && vs->mapsVram(addr))
        {
            vs->vram[addr & 0x7FF] = data;
            return true;
        }
        if (pMapper &&
            pMapper->ppuMapWrite(addr, mapped_addr, data, systemClockCounter))
        {
            if (mapped_addr == 0xFFFFFFFF)
                return true;

            chrROM->write(mapped_addr, data);
            return true;
        }
        return false;
    }

    void Cartridge::saveState(std::ostream &os) const
    {
        if (chrBanks == 0 && chrROM)
            chrROM->saveState(os);
        if (vs)
            vs->save(os);
    }

    void Cartridge::loadState(std::istream &is)
    {
        if (chrBanks == 0 && chrROM)
            chrROM->loadState(is);
        if (vs)
            vs->load(is);
    }

    MirrorMode Cartridge::getMirrorMode() const
    {
        if (vs)
            return MirrorMode::FOUR_SCREEN;
        // Mappers avançados (como MMC1) controlam o Mirroring via software.
        // Verificamos se o Mapper implementa getMirrorMode
        if (pMapper &&
            (mapperID == 1 || mapperID == 4 || mapperID == 5 || mapperID == 7 || mapperID == 9 || mapperID == 10 ||
             mapperID == 11 || mapperID == 144 || mapperID == 15 || mapperID == 16 || mapperID == 17 || mapperID == 19 || mapperID == 21 || mapperID == 22 ||
             mapperID == 23 || mapperID == 24 || mapperID == 26 || mapperID == 27 || mapperID == 64 || mapperID == 68 || mapperID == 69 || mapperID == 71 || mapperID == 83 || mapperID == 85 || mapperID == 90 || mapperID == 150 || mapperID == 187 || mapperID == 189 || mapperID == 51 || mapperID == 58 || mapperID == 202 || mapperID == 52 || mapperID == 91 || mapperID == 210 || mapperID == 211 || mapperID == 212 || mapperID == 228 || mapperID == 164))
        {
            return pMapper->getMirrorMode();
        }
        return mirror;
    }

    std::string Cartridge::calculateRomHash(const std::vector<uint8_t> &buffer)
    {
        uLong crc = crc32(0L, Z_NULL, 0);
        crc = crc32(crc, buffer.data() + 16, buffer.size() - 16);
        std::stringstream ss;
        ss << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << crc;
        return ss.str();
    }
}