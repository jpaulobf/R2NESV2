#include "Window/WindowShortcuts.h"
#include <stdexcept>
#include <initializer_list>
#include <string>

int main()
{
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.windowID = 1;

    auto check = [&](bool expectedHandled, int expectedOpens, int expectedScale)
    {
        int opens = 0, resizes = 0, scale = 0;
        const bool handled = R2NES::Core::handleWindowShortcut(
            event, 1, [&]
            { ++opens; }, [&](int factor)
            { ++resizes; scale = factor; });
        if (handled != expectedHandled || opens != expectedOpens ||
            resizes != (expectedScale != 0) || scale != expectedScale)
            throw std::runtime_error("Unexpected shortcut action for " + std::to_string(event.key.key));
    };

    const SDL_Keycode keys[] = {SDLK_O, SDLK_1, SDLK_2, SDLK_3, SDLK_4};
    for (int scale = 0; scale <= 4; ++scale)
    {
        event.key.key = keys[scale];
        event.key.mod = SDL_KMOD_NONE;
        check(false, 0, 0);
        for (auto ctrl : {SDL_KMOD_LCTRL, SDL_KMOD_RCTRL})
        {
            event.key.mod = ctrl;
            check(true, scale == 0, scale);
            event.key.repeat = true;
            check(true, 0, 0);
            event.key.repeat = false;
            event.key.windowID = 2;
            check(false, 0, 0);
            event.key.windowID = 1;
            event.type = SDL_EVENT_KEY_UP;
            check(false, 0, 0);
            event.type = SDL_EVENT_KEY_DOWN;
        }
    }

    for (auto key : {SDLK_F7, SDLK_F8, SDLK_F9, SDLK_F10})
    {
        event.key.key = key;
        event.key.mod = SDL_KMOD_NONE;
        check(false, 0, 0);
        event.key.mod = SDL_KMOD_LCTRL;
        check(false, 0, 0);
    }

    event.key.key = SDLK_4;
    for (auto extra : {SDL_KMOD_LSHIFT, SDL_KMOD_LALT, SDL_KMOD_LGUI})
    {
        event.key.mod = SDL_KMOD_LCTRL | extra;
        check(false, 0, 0);
    }
    event.key.mod = SDL_KMOD_LCTRL;
    for (auto key : {SDLK_0, SDLK_5, SDLK_F})
    {
        event.key.key = key;
        check(false, 0, 0);
    }
}