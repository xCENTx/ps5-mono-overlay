// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Standalone overlay demonstration.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#include "ps5-overlay.hpp"
#include <cstdio>
#include <unistd.h>

int main()
{
    using namespace NF::Overlay;
    auto report = [](const char* step) { std::printf("%s: %s\n", step, GetErrorString(GetLastError())); };

    if (!Initialize())
    {
        report("Initialize");
        return 1;
    }

    if (BeginFrame())
    {
        DrawRect("panel", 80, 90, 360, 150, {17, 23, 31, 230});
        DrawText("title", 92, 100, "NightFyre Overlay", 24);
        DrawText("status", 92, 144, "Resident host demo", 20);
        if (!EndFrame())
            report("EndFrame");
    }
    sleep(5);
    if (!Hide())
        report("Hide");
    sleep(2);
    if (!Show())
        report("Show");
    sleep(5);
    if (!Shutdown())
    {
        report("Shutdown");
        return 2;
    }
    std::puts("Widgets removed; resident host can be reused by the next payload.");
    return 0;
}
