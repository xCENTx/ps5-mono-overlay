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
    bool SystemUiVisible();
    void Cancel(); // asynchronous release request for system-overlay dismissal
}
