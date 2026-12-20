// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Client-side drawing command validation and frame assembly.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once

#include "Wire.hpp"

namespace NF::Overlay::Client
{
    class Frame
    {
    private:

        bool m_open = false;
        Error m_failure = Error::None;

        // Preserve the first validation failure until the frame is finished or cancelled.
        Error Reject(Error e)
        {
            if (m_failure == Error::None)
                m_failure = e;
            return m_failure;
        }

        Error Ready(const char* id, float x, float y)
        {
            if (!m_open)
                return Error::FrameNotOpen;
            if (m_failure != Error::None)
                return m_failure;
            if (!id || !*id || std::strlen(id) > MaxIdBytes || !std::isfinite(x) || !std::isfinite(y))
                return Reject(Error::InvalidArgument);
            if (request.header.count == MaxCommands)
                return Reject(Error::CapacityExceeded);
            for (unsigned i = 0; i < request.header.count; ++i)
                if (!std::strcmp(id, request.commands[i].id))
                    return Reject(Error::DuplicateId);
            return Error::None;
        }

        void Record(const char* id, Wire::Command& c)
        {
            std::memcpy(c.id, id, std::strlen(id) + 1);
            request.commands[request.header.count++] = c;
        }

    public:

        Wire::Request request{};

        bool IsOpen() const
        {
            return m_open;
        }

        Error Begin()
        {
            if (m_open)
                return Error::FrameAlreadyOpen;
            // Explicitly clear abandoned command bytes without a large stack temporary.
            request.header = {};
            request.header.op = Wire::Op::Frame;
            for (auto& c : request.commands)
                c = {};
            m_open = true;
            return m_failure = Error::None;
        }

        Error Rect(const char* id, float x, float y, float w, float h, Color rgba)
        {
            if (auto e = Ready(id, x, y); e != Error::None)
                return e;
            if (!std::isfinite(w) || !std::isfinite(h) || w <= 0 || h <= 0)
                return Reject(Error::InvalidArgument);
            Wire::Command c{};
            c.kind = Wire::Kind::Rect;
            c.x = x;
            c.y = y;
            c.w = w;
            c.h = h;
            c.color = rgba;
            Record(id, c);
            return Error::None;
        }

        Error Text(const char* id, float x, float y, const char* value, int size, Color rgba)
        {
            if (auto e = Ready(id, x, y); e != Error::None)
                return e;
            if (!value || std::strlen(value) > MaxTextBytes || size < 1 || size > 128)
                return Reject(Error::InvalidArgument);
            Wire::Command c{};
            c.kind = Wire::Kind::Text;
            c.x = x;
            c.y = y;
            c.size = static_cast<unsigned>(size);
            c.color = rgba;
            std::memcpy(c.text, value, std::strlen(value) + 1);
            Record(id, c);
            return Error::None;
        }

        Error Finish()
        {
            if (!m_open)
                return Error::FrameNotOpen;
            m_open = false;
            return m_failure;
        }

        void Cancel()
        {
            m_open = false;
            m_failure = Error::None;
            request.header.count = 0;
        }
    };
}
