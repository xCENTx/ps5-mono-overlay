// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Controller focus acquisition and restoration state.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once
// Controller-focus lease logic adapted from Kabuki (stupiditytries),
// 13.60 port by kalkleven, src/daemon/capture-parent.inc.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdint>

namespace NF::Overlay::Focus
{
    struct Snapshot
    {
        std::int32_t application = -1, controller = -1;
        bool operator==(const Snapshot&) const = default;
    };

    struct Backend
    {
        void* context = nullptr;
        bool (*read)(void*, Snapshot&) = nullptr;
        int (*set)(void*, int) = nullptr;
        int shell = -1;
    };

    class Lease
    {
    private:

        Backend m_api{};
        Snapshot m_saved{};
        bool m_restorePending = false;

        bool Read(Snapshot& s) const
        {
            return m_api.read && m_api.read(m_api.context, s);
        }

    public:

        explicit Lease(Backend backend) : m_api(backend) {}

        bool Pending() const
        {
            return m_restorePending;
        }

        bool Verify() const
        {
            Snapshot now{};
            return m_restorePending && Read(now) && now.application == m_saved.application &&
                   now.controller == m_api.shell;
        }

        bool Acquire()
        {
            if (m_restorePending)
                return Verify();
            Snapshot before{};
            // If ShellUI already owns input (home/system dialog), focus transfer
            // alone cannot make the overlay exclusive. Fail closed in that case.
            if (!m_api.set || m_api.shell <= 0 || !Read(before) || before.application <= 0 || before.controller <= 0 ||
                before.controller == m_api.shell)
                return false;
            m_saved = before;
            m_restorePending = true; // an IPC failure can still change focus
            const int rc = m_api.set(m_api.context, m_api.shell);
            if (rc == 0 && Verify())
                return true;
            (void)Release();
            return false;
        }

        bool Release()
        {
            if (!m_restorePending)
                return true;
            Snapshot now{};
            if (!Read(now))
                return false; // never guess the current owner
            if (now.controller == m_saved.controller || now.application != m_saved.application ||
                now.controller != m_api.shell)
            {
                m_restorePending = false; // system restored/took focus; don't overwrite it
                return true;
            }
            (void)m_api.set(m_api.context, m_saved.controller);
            if (!Read(now))
                return false;
            if (now.controller == m_saved.controller || now.application != m_saved.application ||
                now.controller != m_api.shell)
            {
                m_restorePending = false;
                return true;
            }
            return false; // retained for retry
        }
    };
}
