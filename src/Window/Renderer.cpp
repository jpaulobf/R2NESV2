#include "Window.h"
#include "PPUGPU.h"
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <iostream>
#include <memory>
#include <utility>

namespace R2NES::Core
{
    void Window::detachGui()
    {
        if (ImGui::GetIO().BackendRendererUserData)
            ImGui_ImplSDLRenderer3_Shutdown();
        if (ImGui::GetIO().BackendPlatformUserData)
            ImGui_ImplSDL3_Shutdown();
    }

    void Window::releaseVideo()
    {
        gpu.reset();
        if (shaderTexture)
            SDL_DestroyTexture(std::exchange(shaderTexture, nullptr));
        if (texture)
            SDL_DestroyTexture(std::exchange(texture, nullptr));
        if (renderer)
            SDL_DestroyRenderer(std::exchange(renderer, nullptr));
        if (window)
            SDL_DestroyWindow(std::exchange(window, nullptr));
    }

    // Mantém a janela anterior até o novo driver, a textura e o ImGui estarem prontos.
    bool Window::createRenderer(const char *driver, const char *caption)
    {
        int w = width * scale, h = height * scale;
        int x = SDL_WINDOWPOS_CENTERED, y = SDL_WINDOWPOS_CENTERED;
        if (window)
        {
            SDL_GetWindowSize(window, &w, &h);
            SDL_GetWindowPosition(window, &x, &y);
        }
        std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> candidate(
            SDL_CreateWindow(caption, w, h, SDL_WINDOW_HIDDEN), SDL_DestroyWindow);
        if (!candidate)
            return false;
        SDL_SetWindowPosition(candidate.get(), x, y);
        std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> next(nullptr, SDL_DestroyRenderer);
        std::unique_ptr<PPUGPU> compute;
#ifdef _WIN32
        if (driver && SDL_strcmp(driver, SDL_GPU_RENDERER) == 0)
        {
            const auto props = SDL_CreateProperties();
            if (!props)
                return false;
            if (SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, candidate.get()) &&
                SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, SDL_GPU_RENDERER) &&
                SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "direct3d12"))
                next.reset(SDL_CreateRendererWithProperties(props));
            SDL_DestroyProperties(props);
            compute = std::make_unique<PPUGPU>();
            if (!next || !compute->initialize(next.get()))
                return false;
        }
        else
#endif
            next.reset(SDL_CreateRenderer(candidate.get(), driver));
        if (!next)
            return false;
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> frame(
            SDL_CreateTexture(next.get(), SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height),
            SDL_DestroyTexture);
        if (!frame || !SDL_SetTextureScaleMode(frame.get(), texture ? videoFilter() : SDL_SCALEMODE_PIXELART) ||
            !SDL_SetTextureBlendMode(frame.get(), SDL_BLENDMODE_NONE) ||
            !SDL_SetRenderDrawColor(next.get(), 0, 0, 0, 255))
            return false;

        const auto attach = [](SDL_Window *target, SDL_Renderer *backend)
        {
            return ImGui_ImplSDL3_InitForSDLRenderer(target, backend) && ImGui_ImplSDLRenderer3_Init(backend);
        };
        std::string error;
        if (shader != ShaderType::NONE && !prepareShader(shader, compute.get(), error))
            return SDL_SetError("%s", error.c_str());
        detachGui();
        if (!attach(candidate.get(), next.get()) || !SDL_ShowWindow(candidate.get()))
        {
            detachGui();
            if (window && !attach(window, renderer))
                closed = true;
            return false;
        }
        releaseVideo();
        window = candidate.release();
        renderer = next.release();
        texture = frame.release();
        gpu = std::move(compute);
        if (!gpu)
            cpuRenderer = SDL_GetRendererName(renderer);
        rendererVsyncEnabled = !(vsyncEnabled && !vsyncSuppressed);
        applyVSync(vsyncEnabled && !vsyncSuppressed);
        return true;
    }

    // Executa fora do frame do ImGui e antes de iniciar o próximo lote de emulação.
    void Window::applyPendingRenderer(bool persist)
    {
        if (pendingRenderer.empty() || currentDisplayMode != DisplayMode::WINDOWED)
            return;
        const auto driver = std::exchange(pendingRenderer, {});
        const bool requestGPU = driver == SDL_GPU_RENDERER;
        rendererFailed = false;
        if (requestGPU)
            gpuFailed = false;
        if (driver != SDL_GetRendererName(renderer))
        {
            if (!createRenderer(driver.c_str(), SDL_GetWindowTitle(window)))
            {
                rendererFailed = !requestGPU;
                if (requestGPU)
                    gpuFailed = true;
                std::cerr << "Renderer " << driver << ": " << SDL_GetError() << std::endl;
                return;
            }
            if (displayTransitionCallback)
                displayTransitionCallback();
        }
        if (persist && !gpu)
            configManager.setValue("renderer", cpuRenderer);
    }
}