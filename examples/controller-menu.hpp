// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Shared controller navigation and menu demonstration.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once

#include "ps5-overlay.hpp"

namespace Demo
{
    enum class Action
    {
        None,
        Redraw,
        Show,
        Hide,
        Close
    };

    struct Menu
    {
        bool visible = true;
        bool option = false;
        unsigned selection = 0;

        // Translate controller edges into menu actions without rendering here.
        Action Update(NF::Overlay::InputState input)
        {
            using namespace NF::Overlay;
            if (input.ChordPressed(Button::Left | Button::Options))
            {
                visible = !visible;
                return visible ? Action::Show : Action::Hide;
            }
            if (!visible)
                return Action::None;
            if (input.WasPressed(Button::Circle))
            {
                visible = false;
                return Action::Hide;
            }
            if (input.WasPressed(Button::Up))
            {
                selection = (selection + 2) % 3;
                return Action::Redraw;
            }
            if (input.WasPressed(Button::Down))
            {
                selection = (selection + 1) % 3;
                return Action::Redraw;
            }
            if (input.WasPressed(Button::Cross))
            {
                if (selection == 0)
                {
                    option = !option;
                    return Action::Redraw;
                }
                if (selection == 1)
                {
                    visible = false;
                    return Action::Hide;
                }
                return Action::Close;
            }
            return Action::None;
        }
    };
}
