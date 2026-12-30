#pragma once

#include <SDL3/SDL.h>
#include <array>
#include "GPUShaderPipeline.h"
#include "Common/VideoDot.h"
#include <cstdint>

namespace R2NES::Core
{
    class PPUGPU
    {
    public:
        PPUGPU() = default;
        ~PPUGPU();
        PPUGPU(const PPUGPU &) = delete;
        PPUGPU &operator=(const PPUGPU &) = delete;

        bool initialize(SDL_Renderer *renderer);
        SDL_Texture *present(const uint32_t *dots, float scanlineFactor,
                             SDL_Rect src = {0, 0, 256, 240}, ShaderPassSize viewport = {256, 240});
        bool setShader(const std::filesystem::path &preset, std::string &error);

    private:
#ifdef _WIN32
        SDL_Renderer *renderer_ = nullptr;
        std::unique_ptr<GPUShaderPipeline> effect_;
#endif
        struct Parameters
        {
            VideoDot::ColorTable palettes;
            float scanlineFactor;
            float padding[3];
        } params_{};
        SDL_GPUDevice *device_ = nullptr;
        SDL_GPUComputePipeline *pipeline_ = nullptr;
        SDL_GPUBuffer *input_ = nullptr;
        SDL_GPUTransferBuffer *upload_ = nullptr;
        SDL_GPUTexture *output_ = nullptr;
        SDL_Texture *view_ = nullptr;
    };
}