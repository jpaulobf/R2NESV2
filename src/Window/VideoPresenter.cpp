#include "Window.h"
#include "PPUGPU.h"
#include "Common/VideoDot.h"
#include <algorithm>
#include "VideoLayout.h"
#include "NtscShaderPipeline.h"
#include <SDL3/SDL.h>
#include <string>

namespace R2NES::Core
{
    R2Window::NesVideoLayout Window::currentVideoLayout() const
    {
        int outputWidth = 0, outputHeight = 0;
        SDL_GetRenderOutputSize(renderer, &outputWidth, &outputHeight);
        return R2Window::nesVideoLayout(outputWidth, outputHeight, width, height, cropOverscan,
                                        fullCropOverscan, currentDisplayMode, integerScaling);
    }

    void Window::renderVideo(const uint32_t *pixels, bool layers)
    {
        SDL_RenderClear(renderer);
        const auto [src, dest] = currentVideoLayout();
        const SDL_FRect src_rect{src.x, src.y, src.width, src.height};
        const SDL_FRect dest_rect{dest.x, dest.y, dest.width, dest.height};
        const float factor = scanlines ? 1.0f - scanlinesTransparency / 100.0f : 1.0f;
        if (layers)
        {
            const bool filtered = shader != ShaderType::NONE && dest.width >= 1 && dest.height >= 1;
            const SDL_Rect region{int(src.x), int(src.y), int(src.width), int(src.height)};
            auto *image = gpu ? gpu->present(pixels, factor, region, {int(dest.width), int(dest.height)}) : nullptr;
            if (image && SDL_SetTextureScaleMode(image, filtered ? SDL_SCALEMODE_NEAREST : videoFilter()) &&
                SDL_RenderTexture(renderer, image, filtered ? nullptr : &src_rect, &dest_rect))
                return;

            // O worker já está no quadro seguinte. Recupere a imagem desta cópia.
            SDL_Log("PPUGPU: %s", SDL_GetError());
            gpuFailed = true;
            pendingRenderer = cpuRenderer;
            postProcessBuffer.resize(width * height);
            std::transform(pixels, pixels + width * height, postProcessBuffer.begin(), VideoDot::resolve);
            pixels = postProcessBuffer.data();
        }
        const uint32_t *finalPixels = pixels;

        if (scanlines)
        {
            // Mantém um buffer separado para não modificar o framebuffer fornecido pela PPU.
            if (postProcessBuffer.size() != width * height)
                postProcessBuffer.resize(width * height);

            for (int y = 0; y < height; ++y)
            {
                bool isScanlineRow = (y % 2 != 0);
                uint32_t rowOffset = y * width;

                for (int x = 0; x < width; ++x)
                {
                    uint32_t index = rowOffset + x;
                    uint32_t pixel = pixels[index];

                    if (isScanlineRow)
                    {
                        // Aplica o fator de escurecimento mantendo o canal Alpha
                        pixel = (pixel & 0xFF000000) |
                                (static_cast<uint32_t>(((pixel >> 16) & 0xFF) * factor) << 16) |
                                (static_cast<uint32_t>(((pixel >> 8) & 0xFF) * factor) << 8) |
                                (static_cast<uint32_t>((pixel & 0xFF) * factor));
                    }
                    postProcessBuffer[index] = pixel;
                }
            }
            finalPixels = postProcessBuffer.data();
        }

        SDL_UpdateTexture(texture, nullptr, finalPixels, width * sizeof(uint32_t));

        bool renderedShader = false;
        NtscShaderPipeline *activeShader = shader == ShaderType::SCANLINES ? ntscShader.get()
                                           : shader == ShaderType::HQ2     ? hq2Shader.get()
                                           : shader == ShaderType::SCALEFX ? scaleFxShader.get()
                                           : shader == ShaderType::CRT     ? crtShader.get()
                                           : shader == ShaderType::CRT3D   ? crt3dShader.get()
                                                                           : nullptr;
        if (activeShader && dest_rect.w >= 1 && dest_rect.h >= 1)
        {
            const int outWidth = static_cast<int>(dest_rect.w), outHeight = static_cast<int>(dest_rect.h);
            const int srcX = static_cast<int>(src_rect.x), srcY = static_cast<int>(src_rect.y);
            std::string error;
            if (activeShader->render(finalPixels + srcY * width + srcX, width,
                                     {static_cast<int>(src_rect.w), static_cast<int>(src_rect.h)},
                                     {outWidth, outHeight}, shaderPixels, error))
            {
                if (!shaderTexture || shaderTextureWidth != outWidth || shaderTextureHeight != outHeight)
                {
                    SDL_DestroyTexture(shaderTexture);
                    shaderTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                                      SDL_TEXTUREACCESS_STREAMING, outWidth, outHeight);
                    shaderTextureWidth = outWidth;
                    shaderTextureHeight = outHeight;
                    if (shaderTexture)
                    {
                        SDL_SetTextureBlendMode(shaderTexture, SDL_BLENDMODE_NONE);
                        SDL_SetTextureScaleMode(shaderTexture, SDL_SCALEMODE_NEAREST);
                    }
                }
                if (shaderTexture && SDL_UpdateTexture(shaderTexture, nullptr, shaderPixels.data(), outWidth * sizeof(uint32_t)) &&
                    SDL_RenderTexture(renderer, shaderTexture, nullptr, &dest_rect))
                    renderedShader = true;
                else
                    error = SDL_GetError();
            }
            if (!renderedShader)
            {
                const char *effectName = shader == ShaderType::HQ2       ? "HQ2"
                                         : shader == ShaderType::SCALEFX ? "ScaleFX"
                                         : shader == ShaderType::CRT     ? "CRT 3D"
                                         : shader == ShaderType::CRT3D   ? "CRT"
                                                                         : "Gauss Scanlines";
                shader = ShaderType::NONE;
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, effectName, error.c_str(), window);
            }
        }
        if (!renderedShader)
            SDL_RenderTexture(renderer, texture, &src_rect, &dest_rect);
    }
}