#pragma once
// Controller-focus lease logic adapted from Kabuki (stupiditytries),
// 13.60 port by kalkleven, src/daemon/capture-parent.inc.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdint>

namespace NF::Overlay::Focus
{
    struct Snapshot
    {
        std::int32_t application=-1, controller=-1;
        bool operator==(const Snapshot&) const = default;
    };
    struct Backend
    {
        void* context=nullptr;
        bool (*read)(void*,Snapshot&)=nullptr;
        int (*set)(void*,int)=nullptr;
        int shell=-1;
    };
    class Lease
    {
        Backend api{};
        Snapshot saved{};
        bool pending=false;
        bool Read(Snapshot& s) const { return api.read && api.read(api.context,s); }
    public:
        explicit Lease(Backend backend):api(backend) {}
        bool Pending() const { return pending; }
        bool Verify() const
        {
            Snapshot now{};
            return pending && Read(now) && now.application==saved.application &&
                   now.controller==api.shell;
        }
        bool Acquire()
        {
            if (pending) return Verify();
            Snapshot before{};
            // If ShellUI already owns input (home/system dialog), focus transfer
            // alone cannot make the overlay exclusive. Fail closed in that case.
            if (!api.set || api.shell<=0 || !Read(before) || before.application<=0 ||
                before.controller<=0 || before.controller==api.shell)
                return false;
            saved=before;
            pending=true; // an IPC failure can still change focus
            const int rc=api.set(api.context,api.shell);
            if (rc==0 && Verify()) return true;
            (void)Release();
            return false;
        }
        bool Release(bool allowTransfer=true)
        {
            if (!pending) return true;
            Snapshot now{};
            if (!Read(now)) return false; // never guess the current owner
            if (now.controller==saved.controller || now.application!=saved.application ||
                now.controller!=api.shell)
            {
                pending=false; // system restored/took focus; don't overwrite it
                return true;
            }
            // While Control Center is active, leave ShellUI in control.
            // Still recognize ownership already returned/changed externally.
            if (!allowTransfer) return false;
            (void)api.set(api.context,saved.controller);
            if (!Read(now)) return false;
            if (now.controller==saved.controller || now.application!=saved.application ||
                now.controller!=api.shell)
            {
                pending=false; return true;
            }
            return false; // retained for retry
        }
    };
}
