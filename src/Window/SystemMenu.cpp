#include "Window.h"
#include "Core/IO/VsSystem.h"
#include <imgui.h>
#include <string>

namespace R2NES::Core
{
    void Window::renderSystemMenu()
    {
        if (!ImGui::BeginMenu("System"))
            return;

        auto *vs = cartLoaded && vsMenuCallback ? vsMenuCallback() : nullptr;
        if (ImGui::BeginMenu("Region"))
        {
            const auto region = vs ? RomRegion::Ntsc : romRegion;
            const bool fixed = hasFixedRegion(region);
            const auto selected = fixed ? RegionMode::Auto : regionMode;
            const bool pal = fixed ? region == RomRegion::Pal : selected == RegionMode::Pal;
            const auto option = [&](const char *label, RegionMode mode)
            {
                const bool enabled = !fixed || mode == RegionMode::Auto;
                if (ImGui::MenuItem(label, nullptr, selected == mode, enabled) && selected != mode)
                {
                    regionMode = mode;
                    const bool nextPal = mode == RegionMode::Pal;
                    // Auto and manual NTSC use the same fallback. Keep the current frame and rewind history.
                    if (regionCallback && nextPal != pal)
                        regionCallback(nextPal);
                }
            };
            option("Auto", RegionMode::Auto);
            option("NTSC", RegionMode::Ntsc);
            option("PAL", RegionMode::Pal);
            ImGui::Separator();
            if (vs)
                ImGui::TextDisabled("Vs. System uses NTSC");
            else if (fixed)
                ImGui::TextDisabled("Detected from ROM: %s", pal ? "PAL" : "NTSC");
            else if (region == RomRegion::Multi)
                ImGui::TextDisabled("Multi-region ROM");
            else if (region == RomRegion::Dendy)
                ImGui::TextDisabled("Dendy timing unavailable");
            else if (cartLoaded)
                ImGui::TextDisabled("ROM region unknown");
            if (!fixed && selected == RegionMode::Auto)
                ImGui::TextDisabled(cartLoaded ? "Default: NTSC" : "Detect on ROM load");
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Vs. System", vs != nullptr))
        {
            renderVsMenu(*vs);
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }

    void Window::renderVsMenu(VsSystem &vs)
    {
        ImGui::TextDisabled("Select = coin    Start = play");
        ImGui::MenuItem("Service switch", nullptr, &vs.service);
        ImGui::MenuItem("Swap player controls", nullptr, &vs.swapped);
        ImGui::Separator();
        if (ImGui::BeginMenu("DIP switches"))
        {
            if (vs.mario)
            {
                auto option = [&](const char *name, uint8_t mask, uint8_t bits)
                {
                    if (ImGui::MenuItem(name, nullptr, (vs.dip & mask) == bits))
                        vs.dip = (vs.dip & ~mask) | bits;
                };
                if (ImGui::BeginMenu("Coinage"))
                {
                    const char *names[] = {"1 coin / 1 credit", "1 coin / 3 credits", "3 coins / 1 credit",
                                           "1 coin / 5 credits", "2 coins / 1 credit", "1 coin / 4 credits",
                                           "1 coin / 2 credits", "Free play"};
                    for (int i = 0; i < 8; ++i)
                        option(names[i], 7, i);
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Extra life"))
                {
                    option("100 coins", 0x30, 0);
                    option("150 coins", 0x30, 0x20);
                    option("200 coins", 0x30, 0x10);
                    option("250 coins", 0x30, 0x30);
                    ImGui::EndMenu();
                }
                if (ImGui::MenuItem("Two starting lives", nullptr, (vs.dip & 8) != 0))
                    vs.dip ^= 8;
                if (ImGui::MenuItem("Fast timer", nullptr, (vs.dip & 64) != 0))
                    vs.dip ^= 64;
                if (ImGui::MenuItem("Three continue lives", nullptr, (vs.dip & 128) != 0))
                    vs.dip ^= 128;
                ImGui::Separator();
            }
            for (int bit = 0; bit < 8; ++bit)
            {
                const auto label = "Switch " + std::to_string(bit + 1);
                if (ImGui::MenuItem(label.c_str(), nullptr, (vs.dip & (1 << bit)) != 0))
                    vs.dip ^= 1 << bit;
            }
            if (ImGui::MenuItem("Restore defaults"))
                vs.dip = vs.mario ? 0x10 : 0;
            ImGui::TextDisabled("Some changes require Reset (F12)");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("RGB PPU"))
        {
            const char *names[] = {"2C03", nullptr, "2C04-0001", "2C04-0002", "2C04-0003", "2C04-0004",
                                   nullptr, nullptr, "2C05-01", "2C05-02", "2C05-03", "2C05-04", "2C05-05"};
            for (unsigned i = 0; i < std::size(names); ++i)
                if (names[i] && ImGui::MenuItem(names[i], nullptr, vs.ppu == i))
                    vs.ppu = static_cast<uint8_t>(i);
            ImGui::EndMenu();
        }
    }
}