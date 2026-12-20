// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Shared client/host protocol records and validation.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once

#include "ps5-overlay.hpp"
#include <cmath>
#include <cstring>
#include <type_traits>

namespace NF::Overlay::Wire
{
    // Client and resident host share this binary layout. Keep field order,
    // record sizes, and protocol version compatible across deployments.
    inline constexpr std::uint32_t Magic = 0x4e464f56u;
    inline constexpr std::uint32_t Version = 2;
    enum class Op : std::uint32_t
    {
        Hello = 1,
        Frame,
        Show,
        Hide,
        Status,
        Close,
        EnableInput
    };
    enum class Kind : std::uint32_t
    {
        Rect = 1,
        Text
    };

    struct Header
    {
        std::uint32_t magic = Magic, version = Version;
        Op op = Op::Hello;
        std::uint32_t count = 0;
        std::uint64_t session = 0, sequence = 0;
    };

    struct Command
    {
        Kind kind{};
        float x = 0, y = 0, w = 0, h = 0;
        std::uint32_t size = 0;
        Color color{};
        char id[MaxIdBytes + 1]{};
        char text[MaxTextBytes + 1]{};
    };

    struct Request
    {
        Header header{};
        Command commands[MaxCommands]{};
    };

    struct Response
    {
        std::uint32_t magic = Magic, version = Version;
        std::uint32_t error = 0, visible = 0;
        std::uint64_t session = 0, sequence = 0;
    };

    // Snapshot mailbox is independent of the large drawing requests.
    struct PadSnapshot
    {
        std::uint32_t magic = Magic, version = Version;
        std::uint32_t buttons = 0, connected = 0;
        std::uint64_t session = 0, sampledAt = 0;
    };

    static_assert(sizeof(PadSnapshot) == 32 && std::is_trivially_copyable_v<PadSnapshot>);
    static_assert(sizeof(Header) == 32 && sizeof(Command) == 332);
    static_assert(sizeof(Request) == 42528 && sizeof(Response) == 32);
    static_assert(std::is_trivially_copyable_v<Request> && std::is_trivially_copyable_v<Response>);

    inline bool ValidHeader(const Header& h)
    {
        return h.magic == Magic && h.version == Version && h.session && h.sequence && h.op >= Op::Hello &&
               h.op <= Op::EnableInput && h.count <= MaxCommands && (h.op == Op::Frame || h.count == 0);
    }

    inline bool SameRequest(const Header& a, const Header& b)
    {
        return a.session == b.session && a.sequence == b.sequence;
    }

    inline bool Valid(const Request& r)
    {
        if (!ValidHeader(r.header))
            return false;
        for (unsigned i = 0; i < r.header.count; ++i)
        {
            const auto& c = r.commands[i];
            if (!c.id[0] || !std::memchr(c.id, 0, sizeof c.id) || !std::isfinite(c.x) || !std::isfinite(c.y))
                return false;
            for (unsigned j = 0; j < i; ++j)
                if (!std::strcmp(c.id, r.commands[j].id))
                    return false;
            if (c.kind == Kind::Rect)
            {
                if (!std::isfinite(c.w) || !std::isfinite(c.h) || c.w <= 0 || c.h <= 0)
                    return false;
            }
            else if (c.kind == Kind::Text)
            {
                if (!std::memchr(c.text, 0, sizeof c.text) || c.size < 1 || c.size > 128)
                    return false;
            }
            else
                return false;
        }
        return true;
    }

    inline bool Matches(const Response& r, const Header& h)
    {
        return r.magic == Magic && r.version == Version && r.session == h.session && r.sequence == h.sequence &&
               r.visible <= 1 && r.error <= static_cast<unsigned>(Error::ProtocolError);
    }

    inline Response Reply(const Header& h, Error e, bool shown)
    {
        return {Magic, Version, static_cast<std::uint32_t>(e), shown ? 1u : 0u, h.session, h.sequence};
    }
}
