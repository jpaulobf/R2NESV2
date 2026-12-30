#pragma once

#include <algorithm>
#include "Common/Common.h"

namespace R2Window
{
    struct VideoRect
    {
        float x, y, width, height;
    };

    // Calcula a área relativa ao canto superior esquerdo disponível.
    inline VideoRect videoLayout(float width, float height, float sourceWidth, float sourceHeight, bool stretched)
    {
        if (width <= 0 || height <= 0 || sourceWidth <= 0 || sourceHeight <= 0)
            return {0, 0, 0, 0};
        const float scale = std::min(width / sourceWidth, height / sourceHeight);
        const float w = stretched ? width : sourceWidth * scale;
        const float h = stretched ? height : sourceHeight * scale;
        return {(width - w) * 0.5f, (height - h) * 0.5f, w, h};
    }

    // O renderer SDL do NES utiliza coordenadas inteiras e trunca as dimensões.
    inline VideoRect videoLayoutInteger(int width, int height, double aspect, bool stretched)
    {
        if (width <= 0 || height <= 0 || aspect <= 0)
            return {0, 0, 0, 0};
        if (stretched)
            return {0, 0, static_cast<float>(width), static_cast<float>(height)};
        const double potentialHeight = width / aspect;
        const int w = potentialHeight <= height ? width : static_cast<int>(height * aspect);
        const int h = potentialHeight <= height ? static_cast<int>(potentialHeight) : height;
        return {static_cast<float>((width - w) / 2), static_cast<float>((height - h) / 2),
                static_cast<float>(w), static_cast<float>(h)};
    }

    struct NesVideoLayout
    {
        VideoRect source, destination;

        R2NES::Core::MouseState mapMouse(float x, float y, bool pressed) const
        {
            const auto &d = destination;
            if (x < d.x || y < d.y || x >= d.x + d.width || y >= d.y + d.height)
                return {-1, -1, pressed};
            return {static_cast<int>(source.x + (x - d.x) * source.width / d.width),
                    static_cast<int>(source.y + (y - d.y) * source.height / d.height), pressed};
        }
    };

    inline NesVideoLayout nesVideoLayout(int outputWidth, int outputHeight, int width, int height,
                                         bool crop, bool fullCrop, R2NES::Core::DisplayMode mode,
                                         bool integerScaling = false)
    {
        using R2NES::Core::DisplayMode;
        const int x = fullCrop ? 8 : 0;
        const int y = crop || fullCrop ? 8 : 0;
        const int w = width - 2 * x, h = height - 2 * y;
        const VideoRect source{float(x), float(y), float(w), float(h)};
        if (w <= 0 || h <= 0 || outputWidth <= 0 || outputHeight <= 0)
            return {source, {}};

        if (integerScaling && mode != DisplayMode::FULLSCREEN_STRETCH)
        {
            const int scale = std::min(outputWidth / w, outputHeight / h);
            if (scale >= 1)
                return {source, {float((outputWidth - w * scale) / 2), float((outputHeight - h * scale) / 2), float(w * scale), float(h * scale)}};
            // Se nem 1x couber, reduza proporcionalmente sem cortar a imagem.
            return {source, videoLayoutInteger(outputWidth, outputHeight, double(w) / h, false)};
        }

        const double aspect = fullCrop ? 60.0 / 49.0 : 8.0 / 7.0;
        return {source, videoLayoutInteger(outputWidth, outputHeight, aspect, mode != DisplayMode::FULLSCREEN_ASPECT_8_7)};
    }
}