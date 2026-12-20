#pragma once
#include <cstdint>
#include <cstring>

namespace NF::Overlay::Host
{
    struct PadApi
    {
        int (*foreground)(int*);
        int (*getHandle)(int,int,int);
        int (*open)(int,int,int,const void*);
        int (*read)(int,void*);
        int (*close)(int);
    };
    struct PadReading
    {
        std::uint32_t buttons=0;
        bool connected=false;
    };
    // Read only: do not initialize or terminate ShellUI's pad service, write
    // controller state, change focus or close a handle borrowed from ShellUI.
    class PadReader
    {
        PadApi api;
        int user=-1, handle=-1;
        bool owned=false;
        std::uint64_t nextUser=0, nextOpen=0;
        void Drop()
        {
            if (owned && handle>=0) (void)api.close(handle);
            owned=false; handle=-1;
        }
    public:
        explicit PadReader(PadApi a):api(a) {}
        void Stop() { Drop(); user=-1; nextUser=nextOpen=0; }
        PadReading Read(std::uint64_t now)
        {
            if (now>=nextUser)
            {
                nextUser=now+500;
                int next=-1;
                if (api.foreground(&next)<0 || next<0) next=-1;
                if (next!=user) { Drop(); user=next; nextOpen=now; }
            }
            if (user<0) return {};
            if (handle<0 && now>=nextOpen)
            {
                nextOpen=now+500;
                handle=api.getHandle(user,0,0);
                if (handle<0)
                {
                    handle=api.open(user,0,0,nullptr);
                    owned=handle>=0;
                }
            }
            if (handle<0) return {};
            // Local oversized aligned buffer; digital word at 0, connected
            // byte at 0x4c in the researched native pad record.
            alignas(16) unsigned char raw[256]{};
            if (api.read(handle,raw)<0 || raw[0x4c]==0)
            {
                Drop(); nextOpen=now+500; return {};
            }
            PadReading value{};
            std::memcpy(&value.buttons,raw,sizeof value.buttons);
            value.connected=true;
            return value;
        }
    };
}
