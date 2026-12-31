#pragma once

#include "Common/Common.h"
#include "System/KeyboardMapping.h"
#include <filesystem>
#include <string>

namespace R2NES::Core
{
    enum class RegionMode
    {
        Auto,
        Ntsc,
        Pal
    };
    enum class ProfileScope
    {
        Emulator,
        Game
    };
    enum class ProfileAction
    {
        Save,
        Restore,
        ToggleAuto,
        Delete,
        Defaults
    };

    struct Profile
    {
        int renderer = -1, scale = 3, resolution = -1;
        DisplayMode mode = DisplayMode::WINDOWED;
        SDL_ScaleMode filter = SDL_SCALEMODE_PIXELART;
        PaletteType palette = PaletteType::DEFAULT;
        ShaderType shader = ShaderType::NONE;
        bool gpu = false, vsync = true, integerScaling = false;
        bool scanlines = false, crop = false, fullCrop = true;
        int scanlineLevel = 5;
        bool tiles = true, sprites = true;
        bool sound = true, pulse1 = true, pulse2 = true, triangle = true, noise = true, dmc = true;
        std::array<int, 6> volumes{100, 100, 100, 100, 100, 100};
        R2Keyboard::Mapping keys = R2Keyboard::defaults();
        std::array<bool, 2> joystick{};
        bool invert = false, zapper = false;
        bool fastForward = true, rewind = false, unlimitedSprites = true, overclock = false;
        int rewindLevel = 1, multiplierPercent = 100;
        RegionMode region = RegionMode::Auto;
    };

    class ProfileStore
    {
    public:
        explicit ProfileStore(const std::filesystem::path &directory);
        void selectGame(const std::string &hash);
        bool hasGame() const { return !game_.empty(); }
        bool exists(ProfileScope scope) const;
        bool automatic(ProfileScope scope) const;
        void setAutomatic(bool enabled, ProfileScope scope);
        void save(Profile profile, ProfileScope scope) const;
        Profile restore(ProfileScope scope) const;
        void erase(ProfileScope scope);

    private:
        const std::filesystem::path &path(ProfileScope scope) const;
        std::filesystem::path snapshot_, preferences_, game_;
        bool automatic_ = false, automaticGame_ = false;
    };
}