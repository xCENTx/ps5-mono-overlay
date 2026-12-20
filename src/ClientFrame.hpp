#pragma once
#include "Wire.hpp"

namespace NF::Overlay::Client
{
    class Frame
    {
        bool open = false;
        Error failure = Error::None;
        Error Reject(Error e) { if (failure == Error::None) failure = e; return failure; }
        Error Ready(const char* id, float x, float y)
        {
            if (!open) return Error::FrameNotOpen;
            if (failure != Error::None) return failure;
            if (!id || !*id || std::strlen(id) > MaxIdBytes || !std::isfinite(x) || !std::isfinite(y))
                return Reject(Error::InvalidArgument);
            if (request.header.count == MaxCommands) return Reject(Error::CapacityExceeded);
            for (unsigned i = 0; i < request.header.count; ++i)
                if (!std::strcmp(id, request.commands[i].id)) return Reject(Error::DuplicateId);
            return Error::None;
        }
        void Record(const char* id, Wire::Command& c)
        {
            std::memcpy(c.id, id, std::strlen(id)+1);
            request.commands[request.header.count++] = c;
        }
    public:
        Wire::Request request{};
        bool IsOpen() const { return open; }
        Error Begin()
        {
            if (open) return Error::FrameAlreadyOpen;
            // Explicitly clear abandoned command bytes without a large stack temporary.
            request.header = {};
            request.header.op = Wire::Op::Frame;
            for (auto& c : request.commands) c = {};
            open = true;
            return failure = Error::None;
        }
        Error Rect(const char* id, float x, float y, float w, float h, Color rgba)
        {
            if (auto e = Ready(id,x,y); e != Error::None) return e;
            if (!std::isfinite(w) || !std::isfinite(h) || w <= 0 || h <= 0)
                return Reject(Error::InvalidArgument);
            Wire::Command c{}; c.kind=Wire::Kind::Rect; c.x=x; c.y=y; c.w=w; c.h=h; c.color=rgba;
            Record(id,c); return Error::None;
        }
        Error Text(const char* id, float x, float y, const char* value, int size, Color rgba)
        {
            if (auto e = Ready(id,x,y); e != Error::None) return e;
            if (!value || std::strlen(value) > MaxTextBytes || size < 1 || size > 128)
                return Reject(Error::InvalidArgument);
            Wire::Command c{}; c.kind=Wire::Kind::Text; c.x=x; c.y=y; c.size=static_cast<unsigned>(size); c.color=rgba;
            std::memcpy(c.text,value,std::strlen(value)+1);
            Record(id,c); return Error::None;
        }
        Error Finish()
        {
            if (!open) return Error::FrameNotOpen;
            open = false;
            return failure;
        }
        void Cancel() { open = false; failure = Error::None; request.header.count = 0; }
    };
}
