// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Controller focus restoration interface.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once

namespace NF::Overlay::Focus
{
    // Private native guardian. All ShellCore observation and focus IPC
    // execute serially on its own consumer-process worker.
    bool Start();
    bool Acquire();
    bool Renew();
    bool Release();
    bool Stop();
    bool Active();
}
