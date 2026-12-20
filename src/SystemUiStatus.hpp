#pragma once
// Read-only status layout corroborated by PS5Upload Play and the PS5 Stremio
// port. It is not a raw PS-button event. The payload context requires testing.
#include <cstddef>

namespace NF::Overlay::Focus
{
    enum class SystemUi : int { Unknown=-1, Clear=0, Overlaid=1 };
    inline SystemUi DecodeSystemUi(int rc,const unsigned char* bytes,std::size_t length)
    {
        // event count at 0, system_ui_overlaid boolean at byte 4.
        // Byte 5 is application background status, not a Control Center signal.
        if (rc!=0 || !bytes || length<5 || bytes[4]>1) return SystemUi::Unknown;
        return bytes[4] ? SystemUi::Overlaid : SystemUi::Clear;
    }
    inline SystemUi UpdateSystemUi(SystemUi previous,SystemUi sample)
    {
        // Don't mistake a failed query for the end of an active system overlay.
        if (sample==SystemUi::Unknown && previous==SystemUi::Overlaid) return previous;
        return sample;
    }
}
