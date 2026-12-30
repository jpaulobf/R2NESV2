#pragma once
#include "Core/Cartridge/RomFile.h"
#include <filesystem>
namespace R2NES::System
{
    bool readRomFile(const std::filesystem::path &path, size_t limit, std::vector<uint8_t> &data);
    bool readRomImage(const std::filesystem::path &path, std::vector<uint8_t> &data, std::string *entry = nullptr);
}