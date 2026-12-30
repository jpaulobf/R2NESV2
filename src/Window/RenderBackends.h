#pragma once

#include <SDL3/SDL.h>
#include <string_view>

namespace R2NES::Core
{
    struct RenderBackend
    {
        const char *label;
        const char *driver;
    };

    inline constexpr RenderBackend renderBackends[] = {
        {"Software", "software"}, {"DirectX", "direct3d11"},
        {"OpenGL", "opengl"}, {"Vulkan", "vulkan"}};

    inline bool rendererAvailable(std::string_view driver)
    {
        for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i)
            if (driver == SDL_GetRenderDriver(i))
                return true;
        return false;
    }

    inline const char *initialRenderer(std::string_view saved)
    {
        if (const char *hint = SDL_GetHint(SDL_HINT_RENDER_DRIVER); hint && *hint)
            return nullptr; // A SDL interpreta a lista de drivers fornecida pelo ambiente.
        for (const auto &backend : renderBackends)
            if (saved == backend.driver && rendererAvailable(saved))
                return backend.driver;
#ifdef _WIN32
        return "direct3d11";
#else
        return nullptr;
#endif
    }
}
