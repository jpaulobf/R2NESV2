#pragma once

#include <SDL3/SDL.h>

namespace R2NES::Core
{
    template <typename OpenRom, typename Resize>
    bool handleWindowShortcut(const SDL_Event &event, SDL_WindowID windowId, OpenRom openRom, Resize resize)
    {
        if (event.type != SDL_EVENT_KEY_DOWN || event.key.windowID != windowId ||
            !(event.key.mod & SDL_KMOD_CTRL))
            return false;

        const auto key = event.key.key;
        if (key == SDLK_O)
        {
            if (!event.key.repeat)
                openRom();
            return true;
        }

        if (key < SDLK_1 || key > SDLK_4 || (event.key.mod & (SDL_KMOD_SHIFT | SDL_KMOD_ALT | SDL_KMOD_GUI)))
            return false;

        // Consome também as repetições para não acionar o segundo controle.
        if (!event.key.repeat)
            resize(static_cast<int>(key - SDLK_1) + 1);
        return true;
    }
}