#pragma once
#include "Wire.hpp"

namespace NF::Overlay::Client
{
    class InputTracker
    {
        bool baseline=false;
        std::uint32_t previous=0;
        std::uint64_t lastSample=0;
    public:
        void Reset() { baseline=false; previous=0; lastSample=0; }
        bool Consume(const Wire::PadSnapshot& s, std::uint64_t owner,
                     std::uint64_t now, InputState& out)
        {
            out={};
            if (s.magic!=Wire::Magic || s.version!=Wire::Version ||
                !owner || s.session!=owner || s.connected>1 ||
                !s.sampledAt || now<s.sampledAt || now-s.sampledAt>1000 ||
                s.sampledAt<lastSample)
            {
                Reset(); return false;
            }
            lastSample=s.sampledAt;
            if (!s.connected) { baseline=false; previous=0; return true; }
            out.connected=true;
            out.buttons=s.buttons;
            if (baseline)
            {
                out.pressed=s.buttons & ~previous;
                out.released=previous & ~s.buttons;
            }
            previous=s.buttons;
            baseline=true;
            return true;
        }
    };
}
