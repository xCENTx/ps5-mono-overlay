// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Read-only controller input adapter.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once
#include <cstdint>
#include <cstring>

namespace NF::Overlay::Host
{
    struct PadApi
    {
        int (*foreground)(int*);
        int (*getHandle)(int, int, int);
        int (*open)(int, int, int, const void*);
        int (*read)(int, void*);
        int (*close)(int);
    };

    struct PadReading
    {
        std::uint32_t buttons = 0;
        bool connected = false;
    };

    // Read only: do not initialize or terminate ShellUI's pad service, write
    // controller state, change focus or close a handle borrowed from ShellUI.
    class PadReader
    {
    private:

        PadApi m_api;
        int m_user = -1;
        int m_handle = -1;
        bool m_ownsHandle = false;
        std::uint64_t m_nextUserCheck = 0;
        std::uint64_t m_nextOpen = 0;

        void Drop()
        {
            if (m_ownsHandle && m_handle >= 0)
                (void)m_api.close(m_handle);
            m_ownsHandle = false;
            m_handle = -1;
        }

    public:

        explicit PadReader(PadApi a) : m_api(a) {}

        void Stop()
        {
            Drop();
            m_user = -1;
            m_nextUserCheck = m_nextOpen = 0;
        }

        PadReading Read(std::uint64_t now)
        {
            if (now >= m_nextUserCheck)
            {
                m_nextUserCheck = now + 500;
                int next = -1;
                if (m_api.foreground(&next) < 0 || next < 0)
                    next = -1;
                if (next != m_user)
                {
                    Drop();
                    m_user = next;
                    m_nextOpen = now;
                }
            }
            if (m_user < 0)
                return {};
            if (m_handle < 0 && now >= m_nextOpen)
            {
                m_nextOpen = now + 500;
                m_handle = m_api.getHandle(m_user, 0, 0);
                if (m_handle < 0)
                {
                    m_handle = m_api.open(m_user, 0, 0, nullptr);
                    m_ownsHandle = m_handle >= 0;
                }
            }
            if (m_handle < 0)
                return {};
            // Local oversized aligned buffer; digital word at 0, connected
            // byte at 0x4c in the researched native pad record.
            alignas(16) unsigned char raw[256]{};
            if (m_api.read(m_handle, raw) < 0 || raw[0x4c] == 0)
            {
                Drop();
                m_nextOpen = now + 500;
                return {};
            }
            PadReading value{};
            std::memcpy(&value.buttons, raw, sizeof value.buttons);
            value.connected = true;
            return value;
        }
    };
}
