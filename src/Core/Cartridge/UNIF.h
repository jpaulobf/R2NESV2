#pragma once
#include "Core/Cartridge/RomRegion.h"
#include <cstdint>
#include <string>
#include <vector>

namespace R2NES::Core
{
    struct UNIFBoard
    {
        std::string name;
        int mapper = -1;
        bool unsupported = false;
        RomRegion region = RomRegion::Unknown;
    };

    // Normaliza as placas UNIF explicitamente suportadas, sem alterar a ROM original.
    bool decodeSachenUNIF(const std::vector<uint8_t> &input, std::vector<uint8_t> &ines, std::string &error,
                          UNIFBoard *info = nullptr);
}