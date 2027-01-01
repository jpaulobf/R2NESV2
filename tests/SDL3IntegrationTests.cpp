#include "Window/Window.h"
#include "Window/RenderBackends.h"
#include "Window/PPUGPU.h"
#include "Window/NtscShaderPipeline.h"
#include "Common/VideoDot.h"
#include "System/EmulationWorker.h"
#include <imgui_internal.h>
#include "Window/ScopedImGuiContext.h"
#include "System/AudioManager.h"
#include "System/GameStateManager.h"
#include "Core/NES.h"
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>
#include "TestFixtures.h"

using namespace R2NES::Core;

static void check(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(std::string(message) + ": " + SDL_GetError());
}

static SDL_Window *findWindow(const char *title)
{
    int count = 0;
    SDL_Window **windows = SDL_GetWindows(&count);
    SDL_Window *found = nullptr;
    for (int i = 0; i < count; ++i)
        if (std::strcmp(SDL_GetWindowTitle(windows[i]), title) == 0 && !(SDL_GetWindowFlags(windows[i]) & SDL_WINDOW_HIDDEN))
            found = windows[i];
    SDL_free(windows);
    check(found != nullptr, "Window not found");
    return found;
}

static void poll(Window &window)
{
    // SDL pode terminar um ciclo de polling antes dos eventos recém-enfileirados.
    for (int i = 0; i < 3; ++i)
        window.pollEvents();
}

static void pushKey(SDL_Window *window, SDL_EventType type, SDL_Keycode key, SDL_Keymod mod = SDL_KMOD_NONE)
{
    SDL_Event event{};
    event.type = type;
    event.key.windowID = SDL_GetWindowID(window);
    event.key.key = key;
    event.key.mod = mod;
    event.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
    event.key.down = type == SDL_EVENT_KEY_DOWN;
    check(SDL_PushEvent(&event), "Could not push keyboard event");
}

static ImGuiWindow *openMenu(Window &window, const uint32_t *pixels, const char *label)
{
    window.render(pixels, 60.0f);
    auto *bar = ImGui::FindWindowByName("##MainMenuBar");
    check(bar && bar->Active, "Main menu bar missing");
    ImGui::ActivateItemByID(ImHashStr(label, 0, bar->GetID("##MenuBar")));
    window.render(pixels, 60.0f);
    auto *menu = ImGui::FindWindowByName("###Menu_00");
    check(menu && menu->Active, label);
    return menu;
}

static ImGuiWindow *openOption(Window &window, const uint32_t *pixels, const char *label)
{
    auto *options = openMenu(window, pixels, "Options");
    ImGui::ActivateItemByID(options->GetID(label));
    window.render(pixels, 60.0f);
    auto *menu = ImGui::FindWindowByName("###Menu_01");
    check(menu && menu->Active, label);
    return menu;
}

static ImGuiWindow *openDisplay(Window &window, const uint32_t *pixels)
{
    return openOption(window, pixels, "Display");
}

static void testSystemMenu(Window &window, const uint32_t *pixels)
{
    VsSystem cabinet("98E3C75A", false, 0, 0, false);
    VsSystem *active = nullptr;
    window.setVsMenuCallback([&]
                             { return active; });
    const auto verify = [&](bool loaded, bool enabled)
    {
        window.setCartLoaded(loaded);
        auto *systemMenu = openOption(window, pixels, "System");
        const auto id = systemMenu->GetID("Vs. System");
        check(ImGui::GetCurrentContext()->MenusIdSubmittedThisFrame.contains(id), "Vs. System hidden");
        ImGui::ActivateItemByID(id);
        window.render(pixels, 60.0f);
        auto *submenu = ImGui::FindWindowByName("###Menu_02");
        check(bool(submenu && submenu->Active) == enabled, "Wrong Vs. System availability");
        if (!ImGui::GetCurrentContext()->OpenPopupStack.empty())
            ImGui::ClosePopupToLevel(0, true);
    };
    std::vector<bool> changes;
    window.setRegionCallback([&](bool pal)
                             { changes.push_back(pal); });
    const auto selectRegion = [&](const char *label)
    {
        auto *systemMenu = openOption(window, pixels, "System");
        ImGui::ActivateItemByID(systemMenu->GetID("Region"));
        window.render(pixels, 60.0f);
        auto *region = ImGui::FindWindowByName("###Menu_02");
        check(region && region->Active, "System > Region missing");
        ImGui::ActivateItemByID(region->GetID(label));
        window.render(pixels, 60.0f);
        if (active && std::strcmp(label, "PAL") == 0)
            check(!ImGui::GetCurrentContext()->OpenPopupStack.empty(), "Disabled PAL closed menu");
        if (!ImGui::GetCurrentContext()->OpenPopupStack.empty())
            ImGui::ClosePopupToLevel(0, true);
    };
    verify(false, false);
    verify(true, false);
    selectRegion("PAL");
    check(changes == std::vector<bool>{true}, "PAL unavailable for home console");
    window.setCartLoaded(true, {}, RomRegion::Ntsc);
    selectRegion("PAL");
    selectRegion("NTSC");
    check(changes.size() == 1, "NTSC lock changed preference");
    window.setCartLoaded(true, {}, RomRegion::Pal);
    selectRegion("NTSC");
    selectRegion("PAL");
    check(changes.size() == 1, "PAL lock changed preference");
    window.setCartLoaded(true, {}, RomRegion::Multi);
    selectRegion("NTSC");
    selectRegion("PAL");
    check(changes == std::vector<bool>({true, false, true}), "Multi-region menu blocked");
    active = &cabinet;
    verify(true, true);
    selectRegion("NTSC");
    selectRegion("PAL");
    check(changes.size() == 3, "Vs. region menu changed timing");
    verify(false, false);
    active = nullptr;
    selectRegion("NTSC");
    check(changes == std::vector<bool>({true, false, true, false}), "PAL choice lost after Vs. unload");
    selectRegion("Auto");
    check(changes.size() == 4, "Auto reset NTSC unnecessarily");
    window.setCartLoaded(true, {}, RomRegion::Multi);
    selectRegion("PAL");
    selectRegion("Auto");
    check(changes == std::vector<bool>({true, false, true, false, true, false}), "Auto did not restore NTSC");
    window.setCartLoaded(false);
    window.setRegionCallback({});
    window.setVsMenuCallback({});
}

static void testVideoFilters(Window &window, const uint32_t *pixels)
{
    const auto select = [&](const char *label, SDL_ScaleMode expected)
    {
        auto *menu = openDisplay(window, pixels);
        ImGui::ActivateItemByID(menu->GetID(label));
        window.render(pixels, 60.0f);
        check(window.videoFilter() == expected, label);
    };

    check(window.videoFilter() == SDL_SCALEMODE_PIXELART, "Pixel Art must be the default SDL filter");
    select("Bilinear Filter", SDL_SCALEMODE_LINEAR);
    select("Pixel Art", SDL_SCALEMODE_PIXELART);
    select("Pixel Art", SDL_SCALEMODE_NEAREST);
    select("Bilinear Filter", SDL_SCALEMODE_LINEAR);
    select("Bilinear Filter", SDL_SCALEMODE_NEAREST);
    select("Pixel Art", SDL_SCALEMODE_PIXELART);
}

static void selectRenderer(Window &window, const uint32_t *pixels, const char *label)
{
    auto *display = openDisplay(window, pixels);
    ImGui::ActivateItemByID(display->GetID("Render"));
    window.render(pixels, 60.0f);
    auto *menu = ImGui::FindWindowByName("###Menu_02");
    check(menu && menu->Active, "Render menu did not open");
    ImGui::ActivateItemByID(menu->GetID(label));
    window.render(pixels, 60.0f);
    window.render(pixels, 60.0f);
    check(!window.shouldClose(), "Renderer change closed the session");
}

// Teste opcional em um desktop com os drivers reais, sem o driver dummy do CTest.
static void testNativeRenderers(Window &window)
{
    std::vector<uint32_t> pixels(256 * 240, 0xff336699);
    window.setVSync(false);
    window.render(pixels.data(), 60.0f);
    const auto nativeWindow = []()
    {
        const auto id = reinterpret_cast<intptr_t>(ImGui::GetMainViewport()->PlatformHandle);
        return SDL_GetWindowFromID(static_cast<SDL_WindowID>(id));
    };
    auto *initial = nativeWindow();
    check(initial != nullptr, "No native window");
    const auto *startup = SDL_GetRendererName(SDL_GetRenderer(initial));
    std::cout << "Startup: " << startup << std::endl;
    if (const auto *expected = initialRenderer(Util::ConfigManager().getValue("renderer")))
        check(std::string_view(startup) == expected, "Unexpected startup renderer");
    int w, h;
    check(SDL_GetWindowSize(initial, &w, &h), "Initial dimensions");
    auto *display = openDisplay(window, pixels.data());
    ImGui::ActivateItemByID(display->GetID("Bilinear Filter"));
    window.render(pixels.data(), 60.0f);
    for (const auto &backend : renderBackends)
    {
        if (!rendererAvailable(backend.driver))
            continue;
        poll(window);
        selectRenderer(window, pixels.data(), backend.label);
        poll(window);
        window.render(pixels.data(), 60.0f);
        auto *current = nativeWindow();
        int width, height, sync;
        check(current && SDL_GetWindowSize(current, &width, &height) && w == width && h == height,
              "Window dimensions changed");
        auto *renderer = SDL_GetRenderer(current);
        check(renderer && SDL_GetRenderVSync(renderer, &sync) && !sync, "VSync changed");
        check(window.videoFilter() == SDL_SCALEMODE_LINEAR, "Filter changed");
        std::cout << backend.label << " -> " << SDL_GetRendererName(renderer) << std::endl;
        check(std::string_view(SDL_GetRendererName(renderer)) == backend.driver, "Driver unavailable or switch failed");
    }
}

#ifdef _WIN32
static void toggleGpu(Window &window, const uint32_t *pixels)
{
    auto *display = openDisplay(window, pixels);
    ImGui::ActivateItemByID(display->GetID("Render with GPU"));
    window.render(pixels, 60.0f);
    window.render(pixels, 60.0f);
    poll(window);
}

static void testGpu(Window &window)
{
    window.setCartLoaded(true);
    window.setVSync(false);
    const auto renderer = []()
    {
        const auto id = reinterpret_cast<intptr_t>(ImGui::GetMainViewport()->PlatformHandle);
        return SDL_GetRenderer(SDL_GetWindowFromID(static_cast<SDL_WindowID>(id)));
    };
    std::vector<uint32_t> dots(256 * 240), expected(dots.size()), actual(dots.size());
    window.render(expected.data(), 60);
    const std::string previous = SDL_GetRendererName(renderer());
    toggleGpu(window, expected.data());
    check(window.usesGpuLayers(), "Direct3D 12 did not start");
    auto *backend = renderer();
    for (unsigned i = 0; i < dots.size(); ++i)
    {
        dots[i] = (((i / 8) % VideoDot::BankCount) << 16) | ((i / 8) & 63) | (((i / 512) & 63) << 8) |
                  ((i & 1) ? VideoDot::BackgroundOpaque : 0) | ((i & 2) ? VideoDot::SpriteVisible : 0) |
                  ((i & 4) ? VideoDot::BehindBackground : 0);
        if (i % 17 == 0)
            dots[i] = 0xff123456;
    }
    {
        PPUGPU compute;
        check(compute.initialize(backend), "Compute pipeline");
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> target(
            SDL_CreateTexture(backend, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 256, 240), SDL_DestroyTexture);
        check(bool(target), "Readback target");
        for (int level : {0, 5, 25, 50, 75, 100})
        {
            const float factor = 1.0f - level / 100.0f;
            for (unsigned i = 0; i < dots.size(); ++i)
            {
                const auto c = VideoDot::resolve(dots[i]);
                const auto dim = [&](int shift)
                { return uint32_t(((c >> shift) & 255) * factor) << shift; };
                expected[i] = (i / 256) % 2 ? (c & 0xff000000u) | dim(16) | dim(8) | dim(0) : c;
            }
            auto *image = compute.present(dots.data(), factor);
            check(image && SDL_SetRenderTarget(backend, target.get()) && SDL_RenderTexture(backend, image, nullptr, nullptr),
                  "GPU draw failed");
            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
                SDL_RenderReadPixels(backend, nullptr), SDL_DestroySurface);
            check(surface && SDL_ConvertPixels(256, 240, surface->format, surface->pixels, surface->pitch,
                                               SDL_PIXELFORMAT_ARGB8888, actual.data(), 256 * 4),
                  "GPU readback");
            check(SDL_SetRenderTarget(backend, nullptr), "Restore target");
            if (actual != expected)
            {
                const auto i = std::mismatch(actual.begin(), actual.end(), expected.begin()).first - actual.begin();
                std::cerr << "Scanlines " << level << "% pixel " << i << " dot " << std::hex << dots[i]
                          << " CPU " << expected[i] << " GPU " << actual[i] << std::dec << std::endl;
                throw std::runtime_error("GPU and CPU differ");
            }
        }
        std::transform(dots.begin(), dots.end(), expected.begin(), VideoDot::resolve);
        for (auto name : {"ntsc/ntsc-256px-gauss-scanline.cgp", "hqx/hq2x-visual.cgp",
                          "crt/crt-hyllian-3d-nes.cgp", "crt/crt-lottes.cgp", "scalefx/scalefx-visual.cgp"})
        {
            const auto path = std::filesystem::path(SDL_GetBasePath()) / "shaders" / name;
            NtscShaderPipeline reference;
            std::string error;
            std::cout << name << std::endl;
            if (!compute.setShader(path, error) || !reference.initialize(path, error))
                throw std::runtime_error(error);
            check(!compute.setShader(path.parent_path() / "missing.cgp", error) && !error.empty(),
                  "Invalid preset should preserve the current pipeline");
            for (int trim : {0, 8, 8})
            {
                SDL_Rect src{trim, trim, 256 - 2 * trim, 240 - 2 * trim};
                ShaderPassSize size{256 + 32 * trim, 240 + 26 * trim};
                std::vector<uint32_t> result;
                if (!reference.render(expected.data() + trim * 257, 256, {src.w, src.h}, size, result, error))
                    throw std::runtime_error(error);
                actual.resize(result.size());
                target.reset(SDL_CreateTexture(backend, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                               size.width, size.height));
                auto *image = compute.present(dots.data(), 1.f, src, size);
                check(target && image && SDL_SetRenderTarget(backend, target.get()) &&
                          SDL_RenderTexture(backend, image, nullptr, nullptr),
                      "GPU shader draw");
                std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
                    SDL_RenderReadPixels(backend, nullptr), SDL_DestroySurface);
                check(surface && SDL_ConvertPixels(size.width, size.height, surface->format, surface->pixels,
                                                   surface->pitch, SDL_PIXELFORMAT_ARGB8888, actual.data(), size.width * 4),
                      "Shader readback");
                check(SDL_SetRenderTarget(backend, nullptr), "Restore target");
                if (actual != result)
                {
                    // Compare visible RGB. The presentation texture has blending disabled.
                    int worst = 0;
                    size_t total = 0;
                    for (size_t j = 0; j < actual.size(); ++j)
                        for (int shift : {0, 8, 16})
                        {
                            int d = std::abs(int((actual[j] >> shift) & 255) - int((result[j] >> shift) & 255));
                            worst = std::max(worst, d);
                            total += d;
                        }
                    // D3D11 and D3D12 can round differently at a few sample boundaries.
                    if (worst > 4 || double(total) / (3 * actual.size()) > 0.001)
                        throw std::runtime_error(std::string(name) + " D3D11/D3D12 mismatch, max delta " + std::to_string(worst));
                }
            }
        }
        std::string error;
        check(compute.setShader({}, error), "Disable shader");
    }
    const auto selectShader = [&](const char *label, ShaderType type)
    {
        auto *display = openDisplay(window, expected.data());
        ImGui::ActivateItemByID(display->GetID("Shaders"));
        window.render(expected.data(), 60);
        auto *menu = ImGui::FindWindowByName("###Menu_02");
        check(menu && menu->Active, "Shaders menu did not open");
        ImGui::ActivateItemByID(menu->GetID(label));
        check(window.prepareFrame(60), "Shader selection");
        check(window.currentShader() == type && window.usesGpuLayers(), "Shader disabled GPPU");
        window.presentFrame(dots.data(), true);
        check(window.usesGpuLayers(), "Shader presentation failed");
    };
    selectShader("HQ2", ShaderType::HQ2);
    selectShader("None", ShaderType::NONE);
    selectShader("CRT", ShaderType::CRT3D);
    window.setVSync(true);
    window.setVSyncSuppressed(true);
    int vsync = -1;
    check(SDL_GetRenderVSync(backend, &vsync) && vsync == 0, "GPPU fast forward");
    check(window.prepareFrame(60), "GPU frame");
    window.presentFrame(dots.data(), true);
    window.setVSyncSuppressed(false);
    check(SDL_GetRenderVSync(backend, &vsync) && vsync == 1, "GPPU VSync restore");
    check(window.usesGpuLayers(), "GPU presentation failed");
    toggleGpu(window, expected.data());
    check(!window.usesGpuLayers() && SDL_GetRendererName(renderer()) == previous, "Renderer not restored");
    check(window.currentShader() == ShaderType::CRT3D, "Shader lost on renderer restore");
    toggleGpu(window, expected.data());
    check(window.usesGpuLayers() && window.currentShader() == ShaderType::CRT3D, "Shader lost on GPU restart");
    selectShader("None", ShaderType::NONE);
    toggleGpu(window, expected.data());
    std::cout << "Direct3D 12: 6 exact CPU comparisons and 15 shader comparisons passed. Restored " << previous << std::endl;
}
#endif

static void testRenderMenu(Window &window, SDL_Window *native, const uint32_t *pixels)
{
    check(rendererAvailable("software"), "Software renderer unavailable");
    check(initialRenderer("opengl") == nullptr, "SDL driver override was ignored");
#ifdef _WIN32
    if (rendererAvailable(SDL_GPU_RENDERER))
    {
        window.setCartLoaded(true);
        toggleGpu(window, pixels);
        check(!window.usesGpuLayers() && !window.shouldClose() && SDL_GetRenderer(native),
              "Unavailable D3D12 must preserve the software window");
        window.setCartLoaded(false);
    }
#endif
    selectRenderer(window, pixels, "Software");
    check(Util::ConfigManager().getValue("renderer") == "software", "Renderer selection was not saved");
    auto *renderer = SDL_GetRenderer(native);
    check(renderer && std::string_view(SDL_GetRendererName(renderer)) == "software", "Expected software renderer");
    if (rendererAvailable("opengl"))
    {
        // O driver de vídeo dummy não tem contexto OpenGL.
        selectRenderer(window, pixels, "OpenGL");
        check(SDL_GetRenderer(native) == renderer && window.videoFilter() == SDL_SCALEMODE_PIXELART,
              "An unavailable driver must preserve the window and texture");
        check(Util::ConfigManager().getValue("renderer") == "software", "Failed renderer was saved");
    }
}

static void testWorker(Window &window)
{
    FixtureNES nes("");
    check(nes.insertCartridge("session.nes"), "Worker fixture failed to load");
    R2NES::System::EmulationWorker worker;
    const auto mainThread = std::this_thread::get_id();
    std::thread::id emulationThread;
    std::vector<uint32_t> frame(256 * 240);
    int completed = 0;
    for (int i = 0; i < 3; ++i)
    {
        check(window.prepareFrame(60.0f), "Frame preparation failed");
        std::copy_n(nes.getPpu().getFrameBuffer(), frame.size(), frame.begin());
        std::promise<void> presenting;
        auto ready = presenting.get_future();
        worker.runBatch([&]
                        {
            if (i == 0)
                emulationThread = std::this_thread::get_id();
            check(emulationThread != mainThread && emulationThread == std::this_thread::get_id(),
                  "Emulation must reuse a separate thread");
            check(ready.wait_for(std::chrono::seconds(2)) == std::future_status::ready, "Presentation did not overlap");
            while (!nes.isFrameComplete())
                nes.stepNTSC(true);
            nes.clearFrameComplete();
            ++completed; }, [&]
                        {
            check(std::this_thread::get_id() == mainThread, "Presentation moved off the main thread");
            presenting.set_value();
            window.presentFrame(frame.data()); });
        check(completed == i + 1, "Emulation must finish before the next menu or input event");
    }
    bool caught = false;
    try
    {
        worker.runBatch([&]
                        { ++completed; }, []
                        { throw std::runtime_error("presentation failed"); });
    }
    catch (const std::runtime_error &)
    {
        caught = true;
    }
    check(caught && completed == 4, "Presentation failure left a batch in flight");
    caught = false;
    try
    {
        worker.runBatch([]
                        { throw std::runtime_error("emulation failed"); }, [] {});
    }
    catch (const std::runtime_error &)
    {
        caught = true;
    }
    check(caught, "Worker exception was lost");
    worker.runBatch([&]
                    { ++completed; }, [] {});
    check(completed == 5, "Worker did not recover after an exception");
}

static void testAudio()
{
    R2NES::System::AudioManager audio;
    check(audio.isInitialized(), "Could not initialize audio stream");
    check(audio.getSampleRate() == 44100, "APU input sample rate changed");
    SDL_ClearError();
    for (int i = 0; i < 44100; ++i)
        audio.pushSample(0.125f);
    audio.queueAudio();
    audio.pushSample(-0.125f);
    audio.queueAudio();
    audio.clearQueuedAudio();
    check(*SDL_GetError() == '\0', "Audio stream queue/clear failed");
    audio.close();
    audio.close();
    check(!audio.isInitialized(), "Audio stream survived close");
    audio.initialize();
    check(audio.isInitialized(), "Audio stream did not reopen");
}

static void testInvalidRomPreservesSession(Window &window)
{
    std::vector<uint8_t> rom(16 + 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1a;
    rom[4] = 1;
    std::ofstream file("session.nes", std::ios::binary);
    file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
    file.close();
    FixtureNES nes("");
    nes.setCheatDirectory("no-cheats");
    R2NES::System::GameStateManager manager;
    check(manager.loadRom("session.nes", nes, window), "Valid ROM rejected");
    const auto cart = nes.getBus().cart;
    std::ostringstream before;
    check(nes.saveState(before), "Could not save initial state");
    check(!manager.loadRom("missing.zip", nes, window), "Invalid ROM accepted");
    std::ostringstream after;
    check(nes.isCartridgeLoaded() && nes.getBus().cart == cart && nes.saveState(after) &&
              before.str() == after.str(),
          "Invalid ROM changed active session");
}

static void testBatteryPersistence(Window &window)
{
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = std::filesystem::path("battery-integration") / std::to_string(id);
    std::filesystem::create_directories(directory);
    const auto romPath = directory / "battery.nes";
    std::vector<uint8_t> rom(16 + 16 * 16384, 0);
    rom[0] = 'N';
    rom[1] = 'E';
    rom[2] = 'S';
    rom[3] = 0x1a;
    rom[4] = 16;
    rom[6] = 0x12;
    {
        std::ofstream output(romPath, std::ios::binary);
        output.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        check(static_cast<bool>(output), "Could not create battery ROM");
    }

    NES console;
    R2NES::System::GameStateManager manager;
    manager.setBatteryDirectory(directory / "saves");
    manager.setCheatDirectory(directory / "cheats");
    check(manager.loadRom(romPath.string(), console, window), "Battery ROM rejected");
    console.getBus().cpuWrite(0x6000, 0xA5);
    manager.unloadRom(console, window);
    check(!console.isCartridgeLoaded(), "Unload did not remove cartridge");
    check(manager.loadRom(romPath.string(), console, window), "Battery ROM reload failed");
    check(console.cpuRead(0x6000) == 0xA5, "Battery did not survive unload and reload");
    manager.unloadRom(console, window);
}
static void testProfiles(Window &window, SDL_Window *native, const uint32_t *pixels)
{
    namespace fs = std::filesystem;
    constexpr auto emulator = ProfileScope::Emulator, game = ProfileScope::Game;
    const fs::path directory = "profiles-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    window.setCartLoaded(false);
    window.initializeProfiles(directory);
    const auto shortcut = [&](SDL_Keycode key)
    {
        pushKey(native, SDL_EVENT_KEY_DOWN, key, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
        pushKey(native, SDL_EVENT_KEY_UP, key, SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT);
        poll(window);
    };
    shortcut(SDLK_G);
    check(!fs::exists(directory), "Saved game profile without a cartridge");
    window.setSound(false);
    shortcut(SDLK_E);
    check(window.performProfile(ProfileAction::ToggleAuto, emulator), "Enable startup profile");
    window.setSound(true);
    window.initializeProfiles(directory);
    check(!window.isSoundEnabled(), "Startup profile ignored");

    window.setCartLoaded(true, "BABE5C1C");
    window.setSound(true);
    window.setRewind(true);
    shortcut(SDLK_G);
    ProfileStore store(directory);
    store.selectGame("BABE5C1C");
    auto saved = store.restore(game);
    check(saved.sound && saved.rewind && !store.restore(emulator).sound, "Profile scopes collided");
    saved.region = RegionMode::Pal;
    saved.volumes[4] = 37;
    saved.keys[1][0] = SDLK_Q;
    saved.overclock = true;
    saved.multiplierPercent = 165;
    store.save(saved, game);
    check(window.performProfile(ProfileAction::Restore, emulator), "Restore emulator");
    check(window.performProfile(ProfileAction::ToggleAuto, game), "Enable game profiles");
    check(ProfileStore(directory).automatic(game), "Game preference not persisted");
    int volume = -1;
    bool pal = false, overclock = false;
    R2Keyboard::Mapping keys{};
    window.setVolumeCallback([&](size_t i, int v)
                             { if (i == 4) volume = v; });
    window.setRegionCallback([&](bool enabled)
                             { pal = enabled; });
    window.setCPUOverclockCallback([&](bool enabled, float factor)
                                   { overclock = enabled && factor == 1.65f; });
    window.setKeyboardMappingCallback([&](const auto &mapping)
                                      { keys = mapping; });
    window.setCartLoaded(true, "BABE5C1C", RomRegion::Ntsc);
    check(!pal && window.isSoundEnabled() && volume == 37 && overclock && keys == saved.keys,
          "Game profile failed to apply or overrode fixed NTSC");
    window.setCartLoaded(true, "12345678");
    check(!window.isSoundEnabled() && !overclock && volume == 100, "Game settings leaked to another ROM");
    window.setCartLoaded(true, "BABE5C1C", RomRegion::Multi);
    check(pal && window.isRewindEnabled(), "Multi-region preference not applied");
    store.selectGame("12345678");
    saved.region = RegionMode::Auto;
    saved.volumes[4] = 62;
    store.save(saved, game);
    window.setCartLoaded(true, "12345678");
    check(!pal && volume == 62, "Switch between two game profiles");
    window.setCartLoaded(false);
    check(!pal && !window.isSoundEnabled(), "Unload did not restore original session");

    store.selectGame("BABE5C1C");
    std::ofstream(directory / "games" / "BABE5C1C.ini", std::ios::app) << "bad";
    window.setCartLoaded(true, "BABE5C1C");
    check(!window.isSoundEnabled() && !pal, "Corrupt profile changed session");
    check(window.performProfile(ProfileAction::Delete, game) && !store.exists(game), "Delete game");
    check(window.performProfile(ProfileAction::Defaults, emulator) && window.isSoundEnabled() &&
              store.exists(emulator),
          "Factory defaults changed stored profile");
    auto *menu = openMenu(window, pixels, "Profiles");
    ImGui::ActivateItemByID(menu->GetID("Emulator Profile"));
    window.render(pixels, 60.0f);
    auto *submenu = ImGui::FindWindowByName("###Menu_01");
    check(submenu && submenu->Active, "Emulator Profile submenu missing");
    ImGui::ActivateItemByID(submenu->GetID("Restore Profile"));
    window.render(pixels, 60.0f);
    poll(window);
    check(!window.isSoundEnabled(), "Profile menu did not restore settings");
    check(window.performProfile(ProfileAction::Delete, emulator) && !ProfileStore(directory).automatic(emulator),
          "Delete left startup restore enabled");
    window.setVolumeCallback({});
    window.setRegionCallback({});
    window.setCPUOverclockCallback({});
    window.setKeyboardMappingCallback({});
    window.setCartLoaded(false);
    fs::remove_all(directory);
}

static void testAutoLoad(Window &window)
{
    namespace fs = std::filesystem;
    using Scope = Window::AutoLoadScope;
    const std::string prefix = "auto-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories("savestates");
    const auto makeGame = [&](char id)
    {
        std::vector<uint8_t> rom(16 + 16384);
        std::memcpy(rom.data(), "NES\x1a", 4);
        rom[4] = 1;
        rom[16] = id;
        const auto path = prefix + id + ".nes";
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        return path;
    };
    const auto first = makeGame('a'), second = makeGame('b');
    NES nes;
    R2NES::System::GameStateManager manager;
    auto &clock = nes.getBus().systemClockCounter;
    const auto load = [&](const std::string &path)
    {
        check(manager.loadRom(path, nes, window), "Auto-load ROM rejected");
    };
    const auto save = [&](int slot, unsigned ticks)
    {
        clock = ticks;
        window.setSaveSlot(slot);
        window.setSave(true);
        manager.handleSaveLoadState(nes, window);
    };

    check(!window.canSetGameAutoLoad() && !window.setAutoLoad(Scope::CurrentGame, true), "No game selected");
    check(window.setAutoLoad(Scope::Global, false), "Disable global auto-load");
    load(first);
    check(window.setAutoLoad(Scope::CurrentGame, false), "Disable game auto-load");
    save(3, 300);
    save(2, 200);
    const auto slot = fs::path("savestates") / (prefix + "a.3.sav");
    fs::last_write_time(slot, fs::file_time_type::clock::now() - std::chrono::hours(1));
    window.setSaveSlot(1);
    load(first);
    check(clock == 0 && window.getSaveSlot() == 1, "Loaded while disabled");
    check(window.setAutoLoad(Scope::CurrentGame, true) && clock == 0, "Toggle loaded immediately");
    load(first);
    check(clock == 200 && window.getSaveSlot() == 2, "Newest slot not selected");
    manager.reset(nes, window);
    check(clock == 0, "Reset restored a state");
    load(second);
    check(!window.shouldAutoLoad(), "Game preference leaked");
    save(1, 100);
    load(second);
    check(clock == 0, "Second game unexpectedly restored");
    manager.unloadRom(nes, window);
    check(window.setAutoLoad(Scope::Global, true) && !window.shouldAutoLoad(), "Global without ROM");
    load(second);
    check(clock == 100 && !window.canSetGameAutoLoad(), "Global auto-load");
    load(first);
    check(clock == 200 && !window.setAutoLoad(Scope::CurrentGame, false), "Global did not lock game option");
    check(window.setAutoLoad(Scope::Global, false) && window.shouldAutoLoad(), "Lost per-game selection");
    check(!manager.loadRom("missing.zip", nes, window) && window.shouldAutoLoad(), "Failed open lost preference");
    std::ofstream(slot, std::ios::binary) << "invalid";
    fs::last_write_time(slot, fs::file_time_type::clock::now() + std::chrono::hours(1));
    window.setSaveSlot(1);
    load(first);
    check(clock == 0 && window.getSaveSlot() == 1, "Invalid newest state affected startup");
    check(window.setAutoLoad(Scope::CurrentGame, false), "Clear game auto-load");
    manager.unloadRom(nes, window);
}

static void testGamepads(Window &window)
{
    std::vector<int> buttons;
    std::vector<int> triggers;
    window.setControllerCallback([&](int player, SDL_GamepadButton button, bool pressed)
                                 {
                                     if (button == SDL_GAMEPAD_BUTTON_SOUTH && pressed)
                                         buttons.push_back(player); });
    window.setControllerTriggerCallback([&](int player, SDL_GamepadAxis axis, bool pressed)
                                        {
                                            if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER && pressed)
                                                triggers.push_back(player); });
    window.setPlayerJoystick(1, true);
    window.setPlayerJoystick(2, true);
    SDL_VirtualJoystickDesc description{};
    SDL_INIT_INTERFACE(&description);
    description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    description.naxes = SDL_GAMEPAD_AXIS_COUNT;
    description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    description.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    description.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    description.name = "R2NES SDL3 test gamepad";
    std::array<SDL_JoystickID, 3> ids{};
    for (auto &id : ids)
    {
        id = SDL_AttachVirtualJoystick(&description);
        check(id != 0 && SDL_IsGamepad(id), "Virtual gamepad unavailable");
        poll(window);
    }
    for (auto id : ids)
    {
        SDL_Event event{};
        event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        event.gbutton.which = id;
        event.gbutton.button = SDL_GAMEPAD_BUTTON_SOUTH;
        event.gbutton.down = true;
        check(SDL_PushEvent(&event), "Could not push gamepad button");
        event = {};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.which = id;
        event.gaxis.axis = SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
        event.gaxis.value = 20000;
        check(SDL_PushEvent(&event), "Could not push gamepad trigger");
    }
    poll(window);
    check(buttons == std::vector<int>({1, 2}), "Gamepad buttons reached wrong player");
    check(triggers == std::vector<int>({1, 2}), "Gamepad triggers reached wrong player");
    window.setPlayerJoystick(1, false);
    buttons.clear();
    SDL_Event first{};
    first.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    first.gbutton.which = ids[0];
    first.gbutton.button = SDL_GAMEPAD_BUTTON_SOUTH;
    check(SDL_PushEvent(&first), "Could not push first gamepad button");
    poll(window);
    check(buttons == std::vector<int>({2}), "First gamepad was not assigned to player 2");
    window.setPlayerJoystick(1, true);
    buttons.clear();
    check(SDL_DetachVirtualJoystick(ids[0]), "Could not disconnect gamepad");
    poll(window);
    first.gbutton.which = ids[1];
    check(SDL_PushEvent(&first), "Could not push remaining gamepad button");
    poll(window);
    check(buttons == std::vector<int>({1}), "Remaining gamepad was not reassigned to player 1");
    check(SDL_DetachVirtualJoystick(ids[1]), "Could not disconnect second gamepad");
    check(SDL_DetachVirtualJoystick(ids[2]), "Could not disconnect ignored gamepad");
    poll(window);
    window.setPlayerJoystick(1, false);
    window.setPlayerJoystick(2, false);
    window.setControllerCallback({});
    window.setControllerTriggerCallback({});
}

static void testViewers(Window &window)
{
    DebugWindowManager viewers;
    viewers.openTileViewer(0, 0, 256);
    viewers.openPaletteViewer(0, 0, 256);
    viewers.openRamViewer(0, 0, 256);
    viewers.openDisassembler(0, 0, 256);
    viewers.openOamViewer(0, 0, 256);
    viewers.openVramViewer(0, 0, 256);
    check(viewers.isTileViewerOpen() && viewers.isPaletteViewerOpen() && viewers.isRamViewerOpen() &&
              viewers.isDisassemblerOpen() && viewers.isOamViewerOpen() && viewers.isVramViewerOpen(),
          "A debug viewer failed to open");

    auto *context = ImGui::GetCurrentContext();
    std::array<uint8_t, 2048> memory{};
    std::size_t reads = 0;
    const MemoryAccess access{memory.size(),
                              [&](uint16_t address)
                              {
                                  check(address < memory.size(), "Viewer read outside memory");
                                  ++reads;
                                  return memory[address];
                              },
                              [&](uint16_t address, uint8_t value)
                              { memory.at(address) = value; }};
    viewers.updateRamViewer(access);
    viewers.updateVramViewer(access);
    check(reads == 4096, "Memory viewers did not read both memories");
    // Exercita o último bloco incompleto e o acesso somente leitura.
    const MemoryAccess partial{31, [](uint16_t address)
                               {
                                   check(address < 31, "Partial memory row exceeded size");
                                   return uint8_t{0x41};
                               },
                               {}};
    viewers.updateRamViewer(partial);
    viewers.updateVramViewer(partial);
    viewers.updateRamViewer({});
    viewers.updateVramViewer({});
    std::array<uint32_t, 128 * 128> tiles{};
    tiles.fill(0xFF336699);
    viewers.updateTileViewer(tiles.data(), tiles.data());
    std::array<uint8_t, 32> palette{};
    std::array<uint32_t, 64> colors{};
    viewers.updatePaletteViewer(palette, colors.data());
    std::array<uint8_t, 256> oam{};
    viewers.updateOamViewer(oam);
    bool stepping = false, requested = false;
    viewers.updateDisassembler(0x8000, {{0x8000, "NOP"}}, stepping, requested, 0, 0, 0, 0xFD, 0x24);
    check(ImGui::GetCurrentContext() == context, "Viewer changed main ImGui context");

    SDL_Window *main = findWindow("SDL3 integration");
    SDL_Window *ram = findWindow("R2NES v2 - RAM Viewer");
    int keys = 0;
    window.setKeyCallback([&](SDL_Keycode key, bool)
                          { if (key == SDLK_K) ++keys; });
    pushKey(ram, SDL_EVENT_KEY_DOWN, SDLK_K);
    pushKey(main, SDL_EVENT_KEY_DOWN, SDLK_K);
    pushKey(main, SDL_EVENT_KEY_UP, SDLK_K);
    poll(window);
    check(keys == 2, "Keyboard events crossed window boundaries");
    window.setKeyCallback({});

    check(viewers.closeWindow(SDL_GetWindowID(ram)) == DebugWindow::Ram, "Could not identify viewer close");
    check(!viewers.isRamViewerOpen(), "RAM viewer did not close");
    viewers.openRamViewer(0, 0, 256);
    check(viewers.isRamViewerOpen(), "RAM viewer did not reopen");
    viewers.closeAll();

    // Deixa viewers pertencentes à Window alocados para testar sua destruição antes de SDL_Quit.
    window.openVramViewer();
    window.openOamViewer();
    window.updateVramViewer(access);
    window.updateOamViewer(oam);
    SDL_Window *vram = findWindow("R2NES v2 - VRAM Viewer");
    SDL_Event close{};
    close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = SDL_GetWindowID(vram);
    check(SDL_PushEvent(&close), "Could not push viewer close");
    poll(window);
    check(!window.isVramViewerOpen(), "Viewer close event was ignored");
    check(!window.shouldClose(), "Closing viewer closed main window");
}

int main(int argc, char **argv)
{
    try
    {
        {
            Window window("SDL3 integration", 256, 240, 1);
            check(!window.shouldClose(), "Main window initialization failed");
#ifdef _WIN32
            if (argc == 2 && std::string_view(argv[1]) == "--gpu")
            {
                testGpu(window);
                return 0;
            }
#endif
            if (argc == 2 && std::string_view(argv[1]) == "--renderers")
            {
                testNativeRenderers(window);
                return 0;
            }
            bool effectivePause = false;
            int pauseChanges = 0;
            window.setPauseCallback([&](bool value)
                                    { effectivePause = value; ++pauseChanges; });
            window.setPaused(true);
            window.setMinimizedPaused(true);
            window.setMinimizedPaused(false);
            check(effectivePause && window.isManuallyPaused() && pauseChanges == 1,
                  "Restoring a minimized window must preserve manual pause");
            window.setPaused(false);
            check(!effectivePause && pauseChanges == 2, "Manual resume must clear effective pause");
            window.setMinimizedPaused(true);
            window.setPaused(true);
            window.setPaused(false);
            check(effectivePause && pauseChanges == 3, "Minimization must remain paused after manual resume");
            window.setMinimizedPaused(false);
            check(!effectivePause && pauseChanges == 4, "Restoring must clear minimization pause");
            window.setPauseCallback({});
            testAudio();
            testInvalidRomPreservesSession(window);
            testBatteryPersistence(window);
            testAutoLoad(window);
            testGamepads(window);
            testViewers(window);
            window.setVSync(false);
            window.setVSyncSuppressed(true);
            window.setVSyncSuppressed(false);
            std::array<uint32_t, 256 * 240> pixels{};
            pixels.fill(0xFF336699);
            SDL_Window *mainWindow = findWindow("SDL3 integration");
            int baseWidth = 0, baseHeight = 0;
            for (int scale : {1, 3, 4, 2})
            {
                const auto key = SDLK_1 + scale - 1;
                pushKey(mainWindow, SDL_EVENT_KEY_DOWN, key, SDL_KMOD_LCTRL);
                pushKey(mainWindow, SDL_EVENT_KEY_UP, key, SDL_KMOD_LCTRL);
                poll(window);
                int width = 0, height = 0;
                check(SDL_GetWindowSize(mainWindow, &width, &height), "Could not read window size");
                if (scale == 1)
                {
                    baseWidth = width;
                    baseHeight = height;
                }
                check(width == baseWidth * scale && height == baseHeight * scale,
                      "Ctrl+number did not apply the requested window scale");
            }
            for (const char *label : {"Audio", "Input", "Hacks"})
            {
                openOption(window, pixels.data(), label);
                ImGui::ClosePopupToLevel(0, true);
            }
            testSystemMenu(window, pixels.data());
            testVideoFilters(window, pixels.data());
            testRenderMenu(window, mainWindow, pixels.data());
            testWorker(window);
            testProfiles(window, mainWindow, pixels.data());
            window.setCartLoaded(true);
            window.setRomFile("game-%08x-%n.nes");
            window.render(pixels.data(), 60.0f);
            check(std::string(SDL_GetWindowTitle(mainWindow)).rfind("R2NESV2 - build " R2_APP_VERSION " | FPS: ", 0) == 0,
                  "Window title must use the CMake project version");
            check(std::strstr(SDL_GetWindowTitle(mainWindow), "game-%08x-%n.nes") != nullptr,
                  "ROM name was interpreted as a format string");
            window.setRomFile("second-%s.nes");
            window.render(pixels.data(), 60.0f);
            check(std::strstr(SDL_GetWindowTitle(mainWindow), "second-%s.nes") != nullptr,
                  "Window title did not update after ROM change");
            SDL_Event close{};
            close.type = SDL_EVENT_QUIT;
            check(SDL_PushEvent(&close), "Could not push quit");
            poll(window);
            check(window.shouldClose(), "Quit event ignored");
        }
        check(SDL_WasInit(0) == 0, "SDL survived window teardown");
        std::cout << "SDL3 integration passed (audio, viewers, contexts, keyboard, gamepads, teardown)\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}