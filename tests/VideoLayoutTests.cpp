#include "Window/VideoLayout.h"
#include <cmath>
#include <stdexcept>

static void check(bool value)
{
    if (!value)
        throw std::runtime_error("Incorrect video layout");
}

int main()
{
    using R2NES::Core::DisplayMode;
    using R2Window::nesVideoLayout;
    constexpr auto fullscreen = DisplayMode::FULLSCREEN_ASPECT_8_7;
    const auto original = nesVideoLayout(1920, 1080, 256, 240, false, true, fullscreen);
    check(original.destination.width == 1322 && original.destination.height == 1080);

    const auto full = nesVideoLayout(1921, 1081, 256, 240, false, true, fullscreen, true);
    check(full.destination.x == 480 && full.destination.y == 92);
    check(full.destination.width == 960 && full.destination.height == 896);
    const auto corner = full.mapMouse(480, 92, true);
    check(corner.x == 8 && corner.y == 8 && corner.leftButton);
    const auto last = full.mapMouse(1439, 987, false);
    check(last.x == 247 && last.y == 231 && !last.leftButton);
    check(full.mapMouse(1440, 987, true).x == -1 && full.mapMouse(480, 91, false).y == -1);

    const auto top = nesVideoLayout(768, 720, 256, 240, true, false, DisplayMode::WINDOWED, true);
    check(top.destination.width == 768 && top.destination.height == 672 && top.destination.y == 24);
    const auto native = nesVideoLayout(800, 900, 256, 240, false, false, DisplayMode::WINDOWED, true);
    check(native.destination.x == 16 && native.destination.y == 90);
    check(native.destination.width == 768 && native.destination.height == 720);
    const auto small = nesVideoLayout(128, 128, 256, 240, false, false, fullscreen, true);
    check(small.destination.width == 128 && small.destination.height == 120 && small.destination.y == 4);
    const auto stretch = nesVideoLayout(1920, 1080, 256, 240, false, true, DisplayMode::FULLSCREEN_STRETCH, true);
    check(stretch.destination.width == 1920 && stretch.destination.height == 1080);
    const auto minimized = nesVideoLayout(0, 0, 256, 240, false, false, fullscreen, true);
    check(minimized.destination.width == 0 && minimized.mapMouse(0, 0, false).x == -1);

    const auto aspect = R2Window::videoLayout(1920, 1080, 256, 192, false);
    check(aspect.x == 240 && aspect.y == 0 && aspect.width == 1440 && aspect.height == 1080);
    const auto stretched = R2Window::videoLayout(1920, 1080, 160, 144, true);
    check(stretched.x == 0 && stretched.y == 0 && stretched.width == 1920 && stretched.height == 1080);
    const auto tall = R2Window::videoLayout(900, 1200, 160, 144, false);
    check(tall.x == 0 && std::abs(tall.y - 195) < 0.01f && tall.width == 900 && tall.height == 810);
    const auto nes = R2Window::videoLayoutInteger(1920, 1080, 8.0 / 7.0, false);
    check(nes.x == 343 && nes.y == 0 && nes.width == 1234 && nes.height == 1080);
    const auto cropped = R2Window::videoLayoutInteger(1920, 1080, 60.0 / 49.0, false);
    check(cropped.x == 299 && cropped.y == 0 && cropped.width == 1322 && cropped.height == 1080);
    check(R2Window::videoLayout(0, 1080, 256, 192, false).width == 0);
}