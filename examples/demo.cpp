// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Minimal overlay frame rendering demonstration.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#include "ps5-overlay.hpp"

// Example rendering code to call from an existing ShellUI UI-thread host.
// Input/selection state is supplied by the caller, not this renderer.
bool RenderDemo(bool visible, unsigned selected, bool enabled)
{
    using namespace NF::Overlay;

    if (!BeginFrame())
        return false;
    if (visible)
    {
        if (selected > 2)
            selected = 2;
        constexpr float x = 80, y = 90, width = 360, row = 34;

        DrawRect("panel", x, y, width, 158, {17, 23, 31, 242});
        DrawRect("highlight", x + 6, y + 44 + selected * row, width - 12, row, {37, 86, 148, 255});
        DrawText("title", x + 12, y + 8, "NightFyre Overlay", 24);
        DrawText("option1", x + 12, y + 50, enabled ? "Demo option: ON" : "Demo option: OFF", 20);
        DrawText("option2", x + 12, y + 84, "Sample row", 20);
        DrawText("option3", x + 12, y + 118, "Close", 20);
    }
    return EndFrame();
}

bool ShutdownDemo()
{
    return NF::Overlay::Shutdown();
}
