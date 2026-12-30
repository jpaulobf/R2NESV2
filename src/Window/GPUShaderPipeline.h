#pragma once
#include "ShaderPreset.h"
#include <SDL3/SDL.h>
#include <memory>

namespace R2NES::Core
{
    SDL_Texture *createGPUView(SDL_Renderer *renderer, SDL_GPUTexture *texture, int width, int height);

#ifdef _WIN32
    class GPUShaderPipeline
    {
    public:
        explicit GPUShaderPipeline(SDL_Renderer *r) : renderer(r), device(SDL_GetGPURendererDevice(r)) {}
        ~GPUShaderPipeline();
        GPUShaderPipeline(const GPUShaderPipeline &) = delete;
        GPUShaderPipeline &operator=(const GPUShaderPipeline &) = delete;

        void initialize(const std::filesystem::path &preset);
        SDL_Texture *render(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *input, SDL_Rect src, ShaderPassSize viewport);

    private:
        struct Program
        {
            SDL_GPUGraphicsPipeline *pipeline;
            unsigned distance;
            bool linear;
        };
        void clearTargets();
        SDL_GPUTexture *texture(ShaderPassSize size, SDL_GPUTextureFormat format, bool target);

        SDL_Renderer *renderer;
        SDL_GPUDevice *device;
        SDL_GPUBuffer *vertices = nullptr;
        SDL_GPUSampler *samplers[2]{};
        SDL_GPUTexture *lookup = nullptr, *crop = nullptr, *encoded = nullptr;
        SDL_Texture *view = nullptr;
        std::vector<ShaderPass> passes;
        std::vector<Program> programs;
        std::vector<SDL_GPUTexture *> targets;
        std::vector<ShaderPassSize> sizes;
        ShaderPassSize cached{};
        Uint64 frame = 0;
    };
#endif
}