#pragma once

#include <cstdint>
#include "NESButtons.h"

namespace R2NES::Core::IO
{
    class Controller
    {
    private:
        uint8_t state = 0;
        uint8_t shift = 0;
        bool strobe = false;

    public:
        Controller() {};
        ~Controller() {};

        void writeStrobe(uint8_t data)
        {
            strobe = (data & 1) != 0;
            if (strobe)
                shift = state;
        }

        uint8_t vsReport(const Controller &buttons, bool startHigh) const
        {
            // The cabinet start buttons do not move when the sticks are swapped.
            return (state & ~(BUTTON_SELECT | BUTTON_START)) |
                   (buttons.isPressed(BUTTON_START) ? BUTTON_SELECT : 0) |
                   (startHigh ? BUTTON_START : 0);
        }

        uint8_t readLatched(bool peek)
        {
            const uint8_t bit = shift >> 7;
            if (!peek && !strobe)
                shift = (shift << 1) | 1;
            return bit;
        }

        uint8_t readNextBit()
        {
            if (strobe)
            {
                shift = state;
                return (state & 0x80) > 0;
            }

            return readLatched(false);
        }

        uint8_t peekNextBit() const
        {
            const uint8_t source = strobe ? state : shift;
            return (source & 0x80) > 0;
        }

        uint8_t getShiftState() const { return shift; }
        bool getStrobeState() const { return strobe; }
        void restoreLatch(uint8_t savedShift, bool savedStrobe)
        {
            shift = savedShift;
            strobe = savedStrobe;
        }

        bool isPressed(NESButtons button) const { return (state & button) != 0; }

        void setButton(NESButtons button, bool pressed)
        {
            if (pressed)
                state |= button;
            else
                state &= ~button;
        }
    };
}