#include "Window.h"
#include "RenderBackends.h"
#include "Core/IO/VsSystem.h"
#include <cmath>
#include <iostream>

namespace R2NES::Core
{
    void Window::initializeProfiles(std::filesystem::path directory)
    {
        if (closed || !renderer)
            return;
        if (directory.empty())
        {
            std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("R2NESV2", "R2NESV2"), SDL_free);
            if (!path)
            {
                std::cerr << "Profiles: " << SDL_GetError() << '\n';
                return;
            }
            directory = std::filesystem::u8path(path.get()) / "profiles";
        }
        profiles.emplace(directory);
        const auto scope = ProfileScope::Emulator;
        if (profiles->automatic(scope) && profiles->exists(scope))
            performProfile(ProfileAction::Restore, scope);
    }

    void Window::selectGameProfile(const std::string &hash)
    {
        if (!profiles)
            return;
        profiles->selectGame(hash);
        const auto scope = ProfileScope::Game;
        // Switching between two saved profiles needs only one display and timing transition.
        if (profiles->automatic(scope) && profiles->exists(scope) &&
            performProfile(ProfileAction::Restore, scope))
            return;

        if (beforeGameProfile)
        {
            applyProfile(*beforeGameProfile);
            beforeGameProfile.reset();
        }
        // GameStateManager has already reset port 2 for the new cartridge.
        const auto *vs = cartLoaded && vsMenuCallback ? vsMenuCallback() : nullptr;
        setUseZapper(cartLoaded && (emulatorZapper || (vs && vs->gun)));
        syncRegionPreference();
    }

    bool Window::performProfile(ProfileAction action, ProfileScope scope)
    {
        try
        {
            if (action == ProfileAction::Defaults)
            {
                beforeGameProfile.reset();
                emulatorZapper = false;
                applyProfile(Profile{});
                return true;
            }
            if (!profiles)
                return false;
            if (action == ProfileAction::Save)
                profiles->save(captureProfile(), scope);
            else if (action == ProfileAction::Restore)
            {
                const auto profile = profiles->restore(scope);
                if (scope == ProfileScope::Emulator)
                {
                    beforeGameProfile.reset();
                    emulatorZapper = profile.zapper;
                }
                else if (!beforeGameProfile)
                    beforeGameProfile = captureProfile();
                applyProfile(profile);
            }
            else if (action == ProfileAction::ToggleAuto)
                profiles->setAutomatic(!profiles->automatic(scope), scope);
            else if (action == ProfileAction::Delete)
                profiles->erase(scope);
            return true;
        }
        catch (const std::exception &error)
        {
            std::cerr << "Profiles: " << error.what() << '\n';
            return false;
        }
    }

    Profile Window::captureProfile() const
    {
        Profile p;
        for (size_t i = 0; i < std::size(renderBackends); ++i)
            if (cpuRenderer == renderBackends[i].driver)
                p.renderer = static_cast<int>(i);
        p.gpu = gpu != nullptr;
        p.scale = currentWindowX;
        p.resolution = fullscreenResolution.selected();
        p.mode = currentDisplayMode;
        p.filter = videoFilter();
        p.palette = palettePreset;
        p.shader = shader;
        p.vsync = vsyncEnabled;
        p.integerScaling = integerScaling;
        p.scanlines = scanlines;
        p.scanlineLevel = scanlinesTransparency;
        p.crop = cropOverscan;
        p.fullCrop = fullCropOverscan;
        p.tiles = tilesEnabled;
        p.sprites = spritesEnabled;
        p.sound = soundEnabled;
        p.pulse1 = pulse1Enabled;
        p.pulse2 = pulse2Enabled;
        p.triangle = triangleEnabled;
        p.noise = noiseEnabled;
        p.dmc = dmcEnabled;
        p.volumes = audioVolumes;
        p.keys = keyboardDialog.mapping();
        p.joystick = {playerJoystick[0], playerJoystick[1]};
        p.invert = invertBAYB;
        p.zapper = useZapper;
        p.fastForward = fastForwardEnabled;
        p.rewind = rewindEnabled;
        p.rewindLevel = rewindPrecisionLevel;
        p.unlimitedSprites = unlimitedSprites;
        p.overclock = cpuOverclockEnabled;
        p.multiplierPercent = static_cast<int>(std::lround(cpuMultiplier * 100));
        p.region = regionMode;
        return p;
    }

    void Window::syncRegionPreference()
    {
        // Fixed cartridges ignore manual timing. Defer the preference until the next eligible ROM.
        if (hasFixedRegion(romRegion) || (cartLoaded && vsMenuCallback && vsMenuCallback()))
            return;
        const bool pal = regionMode == RegionMode::Pal;
        if (preferredPal != pal && regionCallback)
            regionCallback(pal);
        preferredPal = pal;
    }

    void Window::applyProfile(const Profile &p)
    {
        ImGui::SetCurrentContext(imguiContext);
        cropOverscan = p.crop;
        fullCropOverscan = p.fullCrop;
        windowResize(p.scale);
        const char *driver = p.renderer < 0 ? initialRenderer("") : renderBackends[p.renderer].driver;
        if (driver && driver != cpuRenderer)
        {
            pendingRenderer = driver;
            applyPendingRenderer(false);
        }
#ifdef _WIN32
        if (p.gpu != static_cast<bool>(gpu))
        {
            pendingRenderer = p.gpu ? SDL_GPU_RENDERER : cpuRenderer;
            applyPendingRenderer(false);
        }
#endif
        fullscreenResolution.selectDesktop();
        if (p.resolution >= 0)
            fullscreenResolution.select(window, p.resolution);
        if (p.mode != DisplayMode::WINDOWED)
            setWindowBorderlessFullscreen(p.mode);
        integerScaling = p.integerScaling;
        setVideoFilter(p.filter);
        setVSync(p.vsync);
        setPalettePreset(p.palette);
        setShader(p.shader);
        setScanlines(p.scanlines);
        scanlinesTransparency = p.scanlineLevel;
        if (tilesEnabled != p.tiles)
            toggleTiles();
        if (spritesEnabled != p.sprites)
            toggleSprites();

        setSound(p.sound);
        setPulse1(p.pulse1);
        setPulse2(p.pulse2);
        setTriangle(p.triangle);
        setNoise(p.noise);
        setDMC(p.dmc);
        audioVolumes = p.volumes;
        if (volumeCallback)
            for (size_t i = 0; i < audioVolumes.size(); ++i)
                volumeCallback(i, audioVolumes[i]);

        keyboardDialog.setMapping(p.keys);
        if (keyboardMappingCallback)
            keyboardMappingCallback(p.keys);
        setPlayerJoystick(1, p.joystick[0]);
        setPlayerJoystick(2, p.joystick[1]);
        setInvertBAYB(p.invert);
        setUseZapper(p.zapper);
        setFastForward(p.fastForward);
        setRewindPrecision(p.rewindLevel);
        setRewind(p.rewind);
        setUnlimitedSprites(p.unlimitedSprites);
        cpuMultiplier = p.multiplierPercent / 100.0f;
        cpuOverclockEnabled = p.overclock;
        if (cpuOverclockCallback)
            cpuOverclockCallback(cpuOverclockEnabled, cpuMultiplier);
        regionMode = p.region;
        syncRegionPreference();
    }

    void Window::renderProfilesMenu()
    {
        if (!ImGui::BeginMenu("Profiles"))
            return;
        for (auto scope : {ProfileScope::Emulator, ProfileScope::Game})
        {
            const bool game = scope == ProfileScope::Game;
            if (!ImGui::BeginMenu(game ? "Game Profile" : "Emulator Profile"))
                continue;
            const bool available = profiles && (!game || profiles->hasGame());
            const bool exists = profiles && profiles->exists(scope);
            const bool automatic = profiles && profiles->automatic(scope);
            if (ImGui::MenuItem(game ? "Save Game Profile" : "Save Profile",
                                game ? "Ctrl+Shift+G" : "Ctrl+Shift+E", false, available))
                pendingProfile = {ProfileAction::Save, scope};
            if (ImGui::MenuItem(game ? "Restore Game Profile" : "Restore Profile", nullptr, false, exists))
                pendingProfile = {ProfileAction::Restore, scope};
            if (ImGui::MenuItem(game ? "Auto-Restore Game Profile" : "Auto-Restore Emulator Profile",
                                nullptr, automatic, profiles && (game || exists || automatic)))
                pendingProfile = {ProfileAction::ToggleAuto, scope};
            if (ImGui::MenuItem(game ? "Delete Game Profile" : "Delete Profile", nullptr, false, exists))
                pendingProfile = {ProfileAction::Delete, scope};
            if (!game)
            {
                ImGui::Separator();
                if (ImGui::MenuItem("Restore Factory Defaults"))
                    pendingProfile = {ProfileAction::Defaults, scope};
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
}