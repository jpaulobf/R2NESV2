#include "ProfileStore.h"
#include "FullscreenController.h"
#include "RenderBackends.h"
#include <zlib.h>
#include "System/AtomicFile.h"
#include <charconv>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace R2NES::Core
{
    namespace
    {
        // Formato canônico: valida todos os campos antes de publicar o perfil.
        template <class Fields>
        void transfer(const std::filesystem::path &path, bool reading, Fields fields)
        {
            std::string source, body;
            if (reading)
            {
                if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) > 8192)
                    throw std::runtime_error("Invalid profile file");
                std::ifstream file(path, std::ios::binary);
                source.resize(8193);
                file.read(source.data(), source.size());
                if (file.bad() || !file.eof())
                    throw std::runtime_error("Cannot read profile");
                source.resize(file.gcount());
            }
            const auto field = [&](const std::string &key, auto &value, long long min = 0, long long max = 1)
            {
                body += key + "=";
                long long number = static_cast<long long>(value);
                if (reading)
                {
                    if (source.size() <= body.size())
                        throw std::runtime_error("Incomplete profile");
                    const auto end = source.data() + source.size();
                    const auto result = std::from_chars(source.data() + body.size(), end, number);
                    if (result.ec != std::errc{} || result.ptr == end || *result.ptr != '\n')
                        throw std::runtime_error("Invalid profile field: " + key);
                }
                if (number < min || number > max)
                    throw std::runtime_error("Out of range: " + key);
                value = static_cast<std::decay_t<decltype(value)>>(number);
                body += std::to_string(number) + "\n";
            };
            int version = 1;
            field("version", version, 1, 1);
            fields(field);
            body += "checksum=" + std::to_string(crc32(0, reinterpret_cast<const Bytef *>(body.data()), static_cast<uInt>(body.size()))) + "\n";
            if (reading)
            {
                if (source != body)
                    throw std::runtime_error("Invalid profile checksum or format");
            }
            else
                System::writeAtomicFile(path, {body.begin(), body.end()});
        }

        void snapshot(const std::filesystem::path &path, Profile &p, bool reading)
        {
            transfer(path, reading, [&](auto field)
                     {
                field("renderer", p.renderer, -1, std::size(renderBackends) - 1);
                field("gpu", p.gpu);
                field("vsync", p.vsync);
                field("scale", p.scale, 1, 4);
                field("mode", p.mode, 0, static_cast<int>(DisplayMode::FULLSCREEN_ASPECT_8_7));
                field("resolution", p.resolution, -1, FullscreenController::count() - 1);
                field("integerScaling", p.integerScaling);
                field("filter", p.filter, SDL_SCALEMODE_NEAREST, SDL_SCALEMODE_PIXELART);
                field("scanlines", p.scanlines);
                field("scanlineLevel", p.scanlineLevel, 5, 25);
                field("crop", p.crop);
                field("fullCrop", p.fullCrop);
                field("palette", p.palette, 0, static_cast<int>(PaletteType::NEON));
                field("shader", p.shader, 0, static_cast<int>(ShaderType::SCALEFX));
                field("tiles", p.tiles);
                field("sprites", p.sprites);
                field("sound", p.sound);
                field("pulse1", p.pulse1);
                field("pulse2", p.pulse2);
                field("triangle", p.triangle);
                field("noise", p.noise);
                field("dmc", p.dmc);
                field("invert", p.invert);
                field("zapper", p.zapper);
                field("fastForward", p.fastForward);
                field("rewind", p.rewind);
                field("rewindLevel", p.rewindLevel, 0, 2);
                field("unlimitedSprites", p.unlimitedSprites);
                field("overclock", p.overclock);
                field("multiplierPercent", p.multiplierPercent, 100, 200);
                field("region", p.region, 0, static_cast<int>(RegionMode::Pal));
                if (p.scanlineLevel % 5 || (p.crop && p.fullCrop))
                    throw std::runtime_error("Invalid display settings");
                for (unsigned i = 0; i < p.volumes.size(); ++i)
                    field("volume" + std::to_string(i), p.volumes[i], 0, 100);
                for (unsigned i = 0; i < p.keys.size(); ++i)
                {
                    field("joystick" + std::to_string(i), p.joystick[i]);
                    for (unsigned j = 0; j < p.keys[i].size(); ++j)
                    {
                        auto &key = p.keys[i][j];
                        field("key" + std::to_string(i) + "_" + std::to_string(j), key, 0,
                              std::numeric_limits<SDL_Keycode>::max());
                        if (key && !R2Keyboard::assignable(key))
                            throw std::runtime_error("Invalid profile key");
                    }
                } });
        }

        void preferences(const std::filesystem::path &path, bool reading, bool &emulator, bool &game)
        {
            transfer(path, reading, [&](auto field)
                     {
                field("autoRestoreEmulator", emulator);
                field("autoRestoreGame", game); });
        }
    }

    ProfileStore::ProfileStore(const std::filesystem::path &directory)
        : snapshot_(directory / "emulator.ini"), preferences_(directory / "preferences.ini")
    {
        try
        {
            bool emulator = false, game = false;
            if (std::filesystem::exists(preferences_))
                preferences(preferences_, true, emulator, game);
            automatic_ = emulator;
            automaticGame_ = game;
        }
        catch (const std::exception &error)
        {
            std::cerr << "Profile preferences: " << error.what() << '\n';
        }
    }

    void ProfileStore::selectGame(const std::string &hash)
    {
        game_.clear();
        if (hash.size() == 8 && hash.find_first_not_of("0123456789ABCDEF") == std::string::npos)
            game_ = snapshot_.parent_path() / "games" / (hash + ".ini");
    }

    const std::filesystem::path &ProfileStore::path(ProfileScope scope) const
    {
        if (scope == ProfileScope::Game && !hasGame())
            throw std::runtime_error("No game loaded");
        return scope == ProfileScope::Game ? game_ : snapshot_;
    }

    bool ProfileStore::exists(ProfileScope scope) const
    {
        if (scope == ProfileScope::Game && !hasGame())
            return false;
        std::error_code ec;
        return std::filesystem::is_regular_file(path(scope), ec);
    }

    bool ProfileStore::automatic(ProfileScope scope) const
    {
        return scope == ProfileScope::Game ? automaticGame_ : automatic_;
    }

    void ProfileStore::setAutomatic(bool enabled, ProfileScope scope)
    {
        bool emulator = scope == ProfileScope::Emulator ? enabled : automatic_;
        bool game = scope == ProfileScope::Game ? enabled : automaticGame_;
        preferences(preferences_, false, emulator, game);
        automatic_ = emulator;
        automaticGame_ = game;
    }

    void ProfileStore::save(Profile profile, ProfileScope scope) const { snapshot(path(scope), profile, false); }

    Profile ProfileStore::restore(ProfileScope scope) const
    {
        Profile profile;
        snapshot(path(scope), profile, true);
        return profile;
    }

    void ProfileStore::erase(ProfileScope scope)
    {
        if (scope == ProfileScope::Emulator && automatic_)
            setAutomatic(false, scope);
        std::filesystem::remove(path(scope));
    }
}