// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Interactive overlay and controller input demonstration.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#include "ps5-overlay.hpp"
#include "controller-menu.hpp"
#include <cstdio>
#include <csignal>
#include <time.h>
#include <unistd.h>

using namespace NF::Overlay;
static volatile std::sig_atomic_t stopping = 0;

static void OnStop(int)
{
    stopping = 1;
}

static bool DrawMenu(const Demo::Menu& menu)
{
    if (!BeginFrame())
        return false;
    DrawRect("panel", 80, 90, 450, 218, {17, 23, 31, 235});
    DrawText("title", 92, 100, "NightFyre Mono Overlay", 24);
    DrawRect("selection", 88, 136 + float(menu.selection) * 40, 434, 36, {28, 100, 205, 245});
    DrawText("option", 96, 142, menu.option ? "Demo Option: ON" : "Test Option: OFF", 20);
    DrawText("hide", 96, 182, "Hide Menu", 20);
    DrawText("close", 96, 222, "Release Payload", 20);
    DrawText("help", 92, 268, "DPad Left + Options: Toggle Menu Visibility", 16);
    return EndFrame();
}

static std::uint64_t Now()
{
    timespec t{};
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0)
        return 0;
    return std::uint64_t(t.tv_sec) * 1000 + std::uint64_t(t.tv_nsec) / 1000000;
}

static void Report(const char* step)
{
    std::printf("%s: %s\n", step, GetErrorString(GetLastError()));
}

int main()
{
    if (!Initialize())
    {
        Report("Initialize");
        return 1;
    }
    std::puts("Controller demo: Left + Options toggle, Up/Down select, Cross accept, Circle/PS/Create hide.");
    std::signal(SIGINT, OnStop);
    std::signal(SIGTERM, OnStop);
    if (!SetInputCapture(true))
    {
        Report("SetInputCapture");
        (void)Shutdown();
        return 2;
    }
    std::puts("Native focus lease: test in a safe/paused game scene first.");
    Demo::Menu menu;
    // Wait for the pad before taking focus. The initial frame is created by
    // the first valid sample rather than displaying an unowned menu.
    menu.visible = false;
    bool hasFrame = false;
    auto lastConnected = Now();
    bool connectedBefore = false;
    bool running = true;
    while (running && !stopping)
    {
        InputState input{};
        const bool sampled = PollInput(input) && input.connected;
        const auto now = Now();
        if (sampled)
        {
            lastConnected = now;
            if (!connectedBefore)
                std::puts("Controller connected.");
            connectedBefore = true;
            if (!hasFrame)
            {
                if (!DrawMenu(menu))
                {
                    Report("DrawMenu");
                    running = false;
                    continue;
                }
                menu.visible = true;
                hasFrame = true;
                continue;
            }
            switch (menu.Update(input))
            {
                case Demo::Action::None:
                    break;
                case Demo::Action::Redraw:
                    if (!DrawMenu(menu))
                    {
                        Report("DrawMenu");
                        menu.visible = false;
                    }
                    break;
                case Demo::Action::Show:
                    if (!Show())
                    {
                        Report("Show");
                        menu.visible = false;
                    }
                    break;
                case Demo::Action::Hide:
                    if (!Hide())
                        Report("Hide");
                    break;
                case Demo::Action::Close:
                    running = false;
                    break;
            }
        }
        else
        {
            if (GetLastError() == Error::DismissedByPS)
                std::puts("PS pressed; menu hidden.");
            else if (GetLastError() == Error::DismissedByShare)
                std::puts("Create/Share pressed; menu hidden.");
            else if (connectedBefore)
                std::puts("Controller unavailable or focus lost; hiding menu.");
            if (menu.visible && hasFrame && !HasInputCapture())
                menu.visible = false;
            connectedBefore = false;
            if (now && now - lastConnected >= 30000)
            {
                std::puts("No usable controller for 30 seconds; closing demo.");
                break;
            }
        }
        usleep(16000);
    }
    for (unsigned i = 0; i < 3 || GetLastError() == Error::FocusCleanupPending; ++i)
    {
        if (Shutdown())
        {
            std::puts("Focus restored; menu closed; resident host retained.");
            return 0;
        }
        Report("Shutdown");
        usleep(250000);
    }
    std::puts("Cleanup was not acknowledged; the next client can retry abandoned widget cleanup.");
    return 2;
}
