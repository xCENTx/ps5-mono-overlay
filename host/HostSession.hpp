// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Host-side menu ownership, rendering, and cleanup.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once
#include "../src/Wire.hpp"

namespace NF::Overlay::Host
{
    // All of this state is owned by the existing UI-thread callback.
    // The worker only exchanges validated request and response records.
    class Session
    {
    private:

        Wire::Request m_saved{};
        std::uint64_t m_owner = 0;
        std::uint64_t m_lastSequence = 0;
        std::uint64_t m_closedOwner = 0;
        std::uint64_t m_inputSequence = 0;
        bool m_wanted = false;
        bool m_attached = false;
        bool m_cleanupPending = false;
        bool m_inputEnabled = false;

        Error Remove()
        {
            m_wanted = false;
            m_attached = false;
            m_cleanupPending = !Shutdown();
            return m_cleanupPending ? GetLastError() : Error::None;
        }

        Error Render()
        {
            if (!m_wanted || !m_saved.header.count)
                return Error::None;
            if (!BeginFrame())
            {
                m_attached = false;
                return GetLastError();
            }
            for (unsigned i = 0; i < m_saved.header.count; ++i)
            {
                const auto& c = m_saved.commands[i];
                if (c.kind == Wire::Kind::Rect)
                    DrawRect(c.id, c.x, c.y, c.w, c.h, c.color);
                else
                    DrawText(c.id, c.x, c.y, c.text, static_cast<int>(c.size), c.color);
            }
            m_attached = EndFrame();
            if (m_attached)
                m_cleanupPending = false;
            else
                m_cleanupPending = GetLastError() == Error::CleanupPending;
            return m_attached ? Error::None : GetLastError();
        }

    public:

        std::uint64_t InputLease() const
        {
            return m_inputEnabled ? m_inputSequence : 0;
        }

        std::uint64_t InputOwner() const
        {
            return m_inputEnabled ? m_owner : 0;
        }

        Wire::Response Process(const Wire::Request& r)
        {
            using Wire::Op;
            Error result = Error::None;
            if (!Wire::Valid(r))
                result = Error::ProtocolError;
            else if (r.header.op == Op::Hello && m_owner == r.header.session && r.header.sequence <= m_lastSequence)
                result = Error::ProtocolError;
            else if (r.header.op == Op::Hello)
            {
                // A new client must clean up any abandoned menu first.
                result = Remove();
                if (result == Error::None)
                {
                    m_owner = r.header.session;
                    m_closedOwner = 0;
                    m_inputEnabled = false;
                    m_lastSequence = r.header.sequence;
                    m_saved.header.count = 0;
                }
            }
            else if (!m_owner && m_closedOwner == r.header.session && r.header.op == Op::Close &&
                     r.header.sequence > m_lastSequence)
            {
                // The previous Close may have succeeded even if its reply was lost.
                m_lastSequence = r.header.sequence;
            }
            else if (!m_owner || m_owner != r.header.session || r.header.sequence <= m_lastSequence)
                result = Error::ProtocolError;
            else
            {
                m_lastSequence = r.header.sequence;
                switch (r.header.op)
                {
                    case Op::Frame:
                        if (r.header.count)
                        {
                            m_saved = r;
                            m_wanted = true;
                            result = Render();
                        }
                        else
                            result = Remove();
                        break;
                    case Op::Show:
                        if (!m_saved.header.count)
                            result = Error::InvalidArgument;
                        else
                        {
                            m_wanted = true;
                            result = Render();
                        }
                        break;
                    case Op::Hide:
                        result = Remove();
                        break;
                    case Op::Status:
                        if (m_cleanupPending)
                            result = Error::CleanupPending;
                        break;
                    case Op::EnableInput:
                        m_inputEnabled = true;
                        m_inputSequence = r.header.sequence;
                        break;
                    case Op::Close:
                        m_inputEnabled = false;
                        result = Remove();
                        if (result == Error::None)
                        {
                            m_closedOwner = m_owner;
                            m_owner = 0;
                            m_saved.header.count = 0;
                        }
                        break;
                    case Op::Hello:
                        break;
                }
            }
            return Wire::Reply(r.header, result, m_attached);
        }

        void Refresh()
        {
            // A failed removal gets retried even without another command.
            if (m_cleanupPending)
            {
                m_cleanupPending = !Shutdown();
                if (m_cleanupPending)
                    return;
            }
            if (m_wanted)
                (void)Render();
        }
    };
}
