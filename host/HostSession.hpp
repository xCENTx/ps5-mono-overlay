#pragma once
#include "../src/Wire.hpp"

namespace NF::Overlay::Host
{
    // All of this state is owned by the existing UI-thread callback.
    // The worker only exchanges validated request and response records.
    class Session
    {
        Wire::Request saved{};
        std::uint64_t owner = 0, lastSequence = 0, closedOwner = 0, inputSequence = 0;
        bool wanted = false, attached = false, cleanup = false, inputEnabled = false;

        Error Remove()
        {
            wanted = false;
            attached = false;
            cleanup = !Shutdown();
            return cleanup ? GetLastError() : Error::None;
        }
        Error Render()
        {
            if (!wanted || !saved.header.count) return Error::None;
            if (!BeginFrame()) { attached = false; return GetLastError(); }
            for (unsigned i = 0; i < saved.header.count; ++i)
            {
                const auto& c = saved.commands[i];
                if (c.kind == Wire::Kind::Rect)
                    DrawRect(c.id, c.x, c.y, c.w, c.h, c.color);
                else
                    DrawText(c.id, c.x, c.y, c.text, static_cast<int>(c.size), c.color);
            }
            attached = EndFrame();
            if (attached) cleanup = false;
            else cleanup = GetLastError() == Error::CleanupPending;
            return attached ? Error::None : GetLastError();
        }
    public:
        std::uint64_t InputLease() const { return inputEnabled ? inputSequence : 0; }
        std::uint64_t InputOwner() const { return inputEnabled ? owner : 0; }
        Wire::Response Process(const Wire::Request& r)
        {
            using Wire::Op;
            Error result = Error::None;
            if (!Wire::Valid(r)) result = Error::ProtocolError;
            else if (r.header.op == Op::Hello && owner == r.header.session && r.header.sequence <= lastSequence)
                result = Error::ProtocolError;
            else if (r.header.op == Op::Hello)
            {
                // A new client must clean up any abandoned menu first.
                result = Remove();
                if (result == Error::None)
                {
                    owner = r.header.session;
                    closedOwner = 0;
                    inputEnabled = false;
                    lastSequence = r.header.sequence;
                    saved.header.count = 0;
                }
            }
            else if (!owner && closedOwner == r.header.session &&
                     r.header.op == Op::Close && r.header.sequence > lastSequence)
            {
                // The previous Close may have succeeded even if its reply was lost.
                lastSequence = r.header.sequence;
            }
            else if (!owner || owner != r.header.session || r.header.sequence <= lastSequence) result = Error::ProtocolError;
            else
            {
                lastSequence = r.header.sequence;
                switch (r.header.op)
                {
                    case Op::Frame:
                        if (r.header.count)
                        {
                            saved = r;
                            wanted = true;
                            result = Render();
                        }
                        else result = Remove();
                        break;
                    case Op::Show:
                        if (!saved.header.count) result = Error::InvalidArgument;
                        else { wanted = true; result = Render(); }
                        break;
                    case Op::Hide: result = Remove(); break;
                    case Op::Status: if (cleanup) result = Error::CleanupPending; break;
                    case Op::EnableInput: inputEnabled = true; inputSequence=r.header.sequence; break;
                    case Op::Close:
                        inputEnabled = false;
                        result = Remove();
                        if (result == Error::None) { closedOwner = owner; owner = 0; saved.header.count = 0; }
                        break;
                    case Op::Hello: break;
                }
            }
            return Wire::Reply(r.header, result, attached);
        }

        void Refresh()
        {
            // A failed removal gets retried even without another command.
            if (cleanup)
            {
                cleanup = !Shutdown();
                if (cleanup) return;
            }
            if (wanted) (void)Render();
        }
    };
}
