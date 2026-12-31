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
            // Keep the user's home-console choice while the arcade board runs in NTSC.
            const bool pal = !vs && palRegion;
            if (ImGui::MenuItem("NTSC", nullptr, !pal) && pal)
            {
                palRegion = false;
                if (regionCallback)
                    regionCallback(false);
            }
            if (ImGui::MenuItem("PAL", nullptr, pal, !vs) && !pal)
            {
                palRegion = true;
                if (regionCallback)
                    regionCallback(true);
            }
            if (vs)
                ImGui::TextDisabled("Vs. System uses NTSC");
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