#pragma once

#include <array>
#include <cstdint>

namespace R2NES::Core
{
    // Mesmo formato de shaders/nes.hlsl. As duas cores são amostras da RAM
    // de paleta no ciclo do pixel, antes de resolver a prioridade do sprite.
    struct VideoDot
    {
        static constexpr uint32_t BackgroundOpaque = 1u << 6;
        static constexpr uint32_t SpriteVisible = 1u << 7;
        static constexpr uint32_t BehindBackground = 1u << 14;
        static constexpr unsigned PaletteCount = 5;
        static const std::array<const uint32_t *, PaletteCount> palettes;

        static uint32_t resolve(uint32_t dot)
        {
            // Ao carregar um estado ou mudar de modo, parte do quadro já é ARGB.
            if (dot >= (PaletteCount << 16))
                return dot;
            const bool blocked = (dot & BackgroundOpaque) && (dot & BehindBackground);
            const auto color = (dot & SpriteVisible) && !blocked ? dot >> 8 : dot;
            return palettes[dot >> 16][color & 63];
        }
    };
}