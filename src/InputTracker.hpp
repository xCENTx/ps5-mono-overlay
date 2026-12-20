// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Controller snapshot validation and button transitions.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once

#include "Wire.hpp"

namespace NF::Overlay::Client
{
    class InputTracker
    {
    private:

        bool m_hasBaseline = false;
        std::uint32_t m_previousButtons = 0;
        std::uint64_t m_lastSample = 0;

    public:

        void Reset()
        {
            m_hasBaseline = false;
            m_previousButtons = 0;
            m_lastSample = 0;
        }

        bool Consume(const Wire::PadSnapshot& s, std::uint64_t owner, std::uint64_t now, InputState& out)
        {
            out = {};
            if (s.magic != Wire::Magic || s.version != Wire::Version || !owner || s.session != owner ||
                s.connected > 1 || !s.sampledAt || now < s.sampledAt || now - s.sampledAt > 1000 ||
                s.sampledAt < m_lastSample)
            {
                Reset();
                return false;
            }
            m_lastSample = s.sampledAt;
            if (!s.connected)
            {
                m_hasBaseline = false;
                m_previousButtons = 0;
                return true;
            }
            out.connected = true;
            out.buttons = s.buttons;
            // A first sample establishes the baseline without generating false button edges.
            if (m_hasBaseline)
            {
                out.pressed = s.buttons & ~m_previousButtons;
                out.released = m_previousButtons & ~s.buttons;
            }
            m_previousButtons = s.buttons;
            m_hasBaseline = true;
            return true;
        }
    };
}
