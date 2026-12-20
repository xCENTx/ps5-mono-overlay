#pragma once
#include "ps5-overlay.hpp"

namespace Demo
{
    enum class Action { None, Redraw, Show, Hide, Close };
    struct Menu
    {
        bool visible=true, option=false;
        unsigned selection=0;
        Action Update(NF::Overlay::InputState input)
        {
            using namespace NF::Overlay;
            if (input.WasPressed(Button::PS))
            {
                if (!visible) return Action::None;
                visible=false; return Action::Hide;
            }
            if (input.ChordPressed(Button::Left | Button::Options))
            {
                visible=!visible;
                return visible ? Action::Show : Action::Hide;
            }
            if (!visible) return Action::None;
            if (input.WasPressed(Button::Circle))
            {
                visible=false; return Action::Hide;
            }
            if (input.WasPressed(Button::Up))
            {
                selection=(selection+2)%3; return Action::Redraw;
            }
            if (input.WasPressed(Button::Down))
            {
                selection=(selection+1)%3; return Action::Redraw;
            }
            if (input.WasPressed(Button::Cross))
            {
                if (selection==0) { option=!option; return Action::Redraw; }
                if (selection==1) { visible=false; return Action::Hide; }
                return Action::Close;
            }
            return Action::None;
        }
    };
}
