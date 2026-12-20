// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Overlay initialization, visibility, and cleanup demonstration.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#include "ps5-overlay.hpp"
#include <cstdio>
#include <unistd.h>

// Normal-return smoke test. Deliberately omit Shutdown so the library's
// unload callback must remove the menu and restore controller ownership.
int main()
{
    using namespace NF::Overlay;
    auto report = [](const char* step) { std::printf("%s: %s\n", step, GetErrorString(GetLastError())); };
    if (!Initialize())
    {
        report("Initialize");
        return 1;
    }
    if (!SetInputCapture(true))
    {
        report("SetInputCapture");
        return 2;
    }
    InputState ready{};
    for (unsigned i = 0; i < 120; ++i)
    {
        if (PollInput(ready) && ready.connected)
            break;
        usleep(16000);
    }
    if (!ready.connected)
    {
        std::puts("Lifecycle demo: no usable controller.");
        return 2;
    }
    if (!BeginFrame())
    {
        report("BeginFrame");
        return 3;
    }
    DrawRect("panel", 80, 90, 420, 100, {17, 23, 31, 235});
    DrawText("message", 92, 104, "NightFyre lifecycle test", 24);
    DrawText("hint", 92, 143, "Returning without Shutdown", 18);
    if (!EndFrame())
    {
        report("EndFrame");
        return 4;
    }
    for (unsigned i = 0; i < 180; ++i)
    {
        InputState input{};
        if (!PollInput(input) && GetLastError() != Error::None)
        {
            report("PollInput");
            break;
        }
        usleep(16000);
    }
    std::puts("Lifecycle demo: returning without explicit Shutdown.");
    return 0;
}
