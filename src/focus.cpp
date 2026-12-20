// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Controller focus adapter and restoration coordination.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

// Controller-focus observation and guarded native transfer adapted from
// Kabuki (stupiditytries/kabuki-ps5), 13.60 port by kalkleven.
// Source: src/daemon/capture-parent.inc (GPL-3.0-or-later).
// No game/ShellCore writes or code hooks. Only the native focus setter.
#include "FocusGuard.hpp"
#include "FocusLease.hpp"
#include "pbz-paths.h"
#include "stable_sampler/proc_rw_v960.hpp"
#include <atomic>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>
extern "C"
{
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
    int sceLncUtilInitialize();
    int sceLncUtilSetControllerFocus(int app);
    int sceKernelGetAppInfo(pid_t, void*);
}

namespace NF::Overlay::Focus
{
    namespace
    {
        // Firmware-specific native focus adapter (validated on 13.60).
        constexpr std::uint32_t Firmware = 0x13600007u;

        struct Native
        {
            pid_t core = -1;
            std::uintptr_t base = 0, manager = 0;
            int shell = -1;
        };

        // Keep focus diagnostics inside the overlay's own log directory.
        void Note(const char* format, ...)
        {
            char message[384]{};
            va_list args;
            va_start(args, format);
            std::vsnprintf(message, sizeof message, format, args);
            va_end(args);
            std::puts(message);
            const char* path = PBZ_LOG_DIR "/focus.log";
            auto* fp = std::fopen(path, "ab");
            if (!fp)
                return;
            if (std::fseek(fp, 0, SEEK_END) == 0 && std::ftell(fp) > 16384)
            {
                std::fclose(fp);
                fp = std::fopen(path, "wb");
                if (!fp)
                    return;
            }
            std::fprintf(fp, "%s\n", message);
            std::fclose(fp);
        }

        bool UserAddress(std::uintptr_t p)
        {
            return p >= 0x10000 && p < 0x800000000000ULL;
        }

        std::uint64_t Now()
        {
            timespec t{};
            if (clock_gettime(CLOCK_MONOTONIC, &t))
                return 0;
            return std::uint64_t(t.tv_sec) * 1000 + std::uint64_t(t.tv_nsec) / 1000000;
        }

        // Exact process-name lookup, same sysctl source as Kabuki's parent.
        pid_t FindProcess(const char* name)
        {
            int mib[] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
            std::size_t size = 0;
            if (sysctl(mib, 4, nullptr, &size, nullptr, 0) || !size || size > 16 * 1024 * 1024)
                return -1;
            const auto capacity = size;
            auto* data = static_cast<char*>(std::malloc(capacity));
            if (!data)
                return -1;
            pid_t pid = -1;
            if (!sysctl(mib, 4, data, &size, nullptr, 0) && size <= capacity)
            {
                char elf[64]{};
                std::snprintf(elf, sizeof elf, "%s.elf", name);
                for (std::size_t i = 0; i + sizeof(int) <= size;)
                {
                    int length = 0;
                    std::memcpy(&length, data + i, sizeof length);
                    if (length < static_cast<int>(sizeof(kinfo_proc)) || static_cast<std::size_t>(length) > size - i)
                    {
                        pid = -1;
                        break;
                    }
                    const auto* p = reinterpret_cast<const kinfo_proc*>(data + i);
                    if (std::memchr(p->ki_comm, 0, sizeof p->ki_comm) &&
                        (!std::strcmp(p->ki_comm, name) || !std::strcmp(p->ki_comm, elf)) && p->ki_pid > 1 &&
                        p->ki_stat != SSTOP && p->ki_stat != SZOMB && !(p->ki_flag & P_WEXIT))
                    {
                        if (pid > 0)
                        {
                            pid = -1;
                            break;
                        } // ambiguous identity
                        pid = p->ki_pid;
                    }
                    i += static_cast<std::size_t>(length);
                }
            }
            std::free(data);
            return pid;
        }

        bool ReadNative(const Native& n, std::uintptr_t address, void* out, std::size_t size)
        {
            return UserAddress(address) && UserAddress(address + size - 1) &&
                   mdbg_copyout(n.core, static_cast<intptr_t>(address), out, size) == 0;
        }

        bool Fingerprint(const Native& n, std::uintptr_t offset, std::size_t size, std::uint64_t expected)
        {
            unsigned char bytes[64]{};
            if (size > sizeof bytes || !ReadNative(n, n.base + offset, bytes, size))
            {
                Note("FOCUS fingerprint %llx read failed", (unsigned long long)offset);
                return false;
            }
            std::uint64_t hash = 0xcbf29ce484222325ULL;
            for (std::size_t i = 0; i < size; ++i)
                hash = (hash ^ bytes[i]) * 0x100000001b3ULL;
            Note("FOCUS fingerprint %llx %s", (unsigned long long)offset, hash == expected ? "matched" : "rejected");
            return hash == expected;
        }

        bool SnapshotNative(void* context, Snapshot& out)
        {
            const auto& n = *static_cast<const Native*>(context);
            std::uintptr_t manager = 0, after = 0;
            Snapshot repeat{};
            // Kabuki 13.60: separate application and controller owners.
            return ReadNative(n, n.base + 0x20d30f0, &manager, sizeof manager) && manager == n.manager &&
                   UserAddress(manager) && ReadNative(n, manager + 8, &out, sizeof out) &&
                   ReadNative(n, manager + 8, &repeat, sizeof repeat) &&
                   ReadNative(n, n.base + 0x20d30f0, &after, sizeof after) && manager == after && out == repeat &&
                   out.application >= -1 && out.controller >= -1;
        }

        int SetNative(void*, int app)
        {
            const int rc = sceLncUtilSetControllerFocus(app);
            Note("FOCUS native transfer app=0x%08x rc=0x%08x", static_cast<unsigned>(app), static_cast<unsigned>(rc));
            return rc;
        }

        bool Prepare(Native& n)
        {
            if (common_fps::ps5::stable_sampler::firmware_sdk_version() != Firmware)
                return false;
            n.core = FindProcess("SceShellCore");
            const auto shellPid = FindProcess("SceShellUI");
            if (n.core <= 1 || shellPid <= 1)
            {
                Note("FOCUS missing process identity core=%d shell=%d", n.core, shellPid);
                return false;
            }
            std::uint32_t handle = 0;
            if (kernel_dynlib_handle(n.core, "SceShellCore.elf", &handle))
                handle = 0;
            n.base = static_cast<std::uintptr_t>(kernel_dynlib_mapbase_addr(n.core, handle));
            // Exact 13.60 fingerprints from kalkleven's Kabuki port.
            if (!UserAddress(n.base) || !Fingerprint(n, 0x6a4880, 40, 0xd15dc735f907ea34ULL) ||
                !Fingerprint(n, 0x6eeb30, 29, 0x1a394c083b0a9224ULL) ||
                !Fingerprint(n, 0x69e334, 16, 0x4bb0a4a243e6241eULL) ||
                !ReadNative(n, n.base + 0x20d30f0, &n.manager, sizeof n.manager) || !UserAddress(n.manager))
                return false;
            alignas(16) unsigned char info[256]{};
            const int rc = sceKernelGetAppInfo(shellPid, info);
            std::memcpy(&n.shell, info, sizeof n.shell);
            Snapshot s{};
            if (rc || n.shell <= 0 || !SnapshotNative(&n, s))
                return false;
            const int init = sceLncUtilInitialize();
            if (init != 0)
            {
                Note("FOCUS LncUtil init rc=0x%08x", static_cast<unsigned>(init));
                return false;
            }
            Note("FOCUS prepared shell=0x%08x app=0x%08x controller=0x%08x", static_cast<unsigned>(n.shell),
                 static_cast<unsigned>(s.application), static_cast<unsigned>(s.controller));
            return true;
        }

        enum Phase : int
        {
            Idle,
            Acquiring,
            Held,
            Restoring,
            Failed
        };

        // The worker owns the lease; the consumer requests and acknowledges changes.
        std::atomic<int> ready{0};
        std::atomic<int> phase{Idle};
        std::atomic<bool> stop{false};
        std::atomic<bool> requested{false};
        std::atomic<std::uint64_t> deadline{0};
        std::atomic<unsigned> generation{0};
        std::atomic<unsigned> processed{0};
        pthread_t worker{};
        bool started = false; // consumer thread only

        void* Run(void*)
        {
            Native native{};
            if (!Prepare(native))
            {
                Note("FOCUS preflight failed; no ownership change.");
                ready = -1;
                return nullptr;
            }
            Lease lease({&native, SnapshotNative, SetNative, native.shell});
            ready = 1;
            unsigned attempted = 0;
            std::uint64_t nextVerify = 0;
            while (!stop.load() || lease.Pending())
            {
                const auto now = Now();
                const auto gen = generation.load();
                const bool want = !stop.load() && requested.load() && now && now < deadline.load();
                if (lease.Pending() && (!want || phase.load() != Held || (now >= nextVerify && !lease.Verify())))
                {
                    // A stale client, failed read or system focus change ends
                    // the opening. Do not automatically steal focus back.
                    requested = false;
                    phase = Restoring;
                    if (lease.Release())
                    {
                        phase = Idle;
                        Note("FOCUS released or relinquished.");
                    }
                    else
                        usleep(100000);
                }
                else if (lease.Pending() && now >= nextVerify)
                    nextVerify = now + 100;
                if (want && requested.load() && !lease.Pending() && gen != attempted)
                {
                    attempted = gen;
                    phase = Acquiring;
                    const bool acquired = lease.Acquire();
                    if (acquired && requested.load() && Now() < deadline.load())
                    {
                        phase = Held;
                        nextVerify = Now() + 100;
                        Note("FOCUS acquired.");
                    }
                    else
                    {
                        requested = false;
                        phase = lease.Pending() ? Restoring : Failed;
                        Note("FOCUS acquisition not confirmed.");
                    }
                    processed = gen;
                }
                if (!lease.Pending() && !requested.load() && phase.load() != Acquiring)
                {
                    phase = Idle;
                    processed = generation.load(); // acknowledge release only after the lease is clear
                }
                usleep(25000);
            }
            ready = 0;
            phase = Idle;
            return nullptr;
        }

        bool WaitForRelease()
        {
            for (unsigned i = 0; i < 100; ++i)
            {
                const auto p = phase.load();
                if (p == Idle || p == Failed)
                    return true;
                usleep(20000);
            }
            return false;
        }
    }

    bool Start()
    {
        if (started)
            return ready.load() == 1;
        ready = 0;
        phase = Idle;
        stop = false;
        requested = false;
        deadline = 0;
        generation = 0;
        processed = 0;
        if (pthread_create(&worker, nullptr, Run, nullptr) != 0)
            return false;
        started = true;
        for (unsigned i = 0; i < 150 && ready.load() == 0; ++i)
            usleep(20000);
        if (ready.load() == 1)
            return true;
        stop = true; // no request was ever issued
        if (ready.load() == -1)
        {
            pthread_join(worker, nullptr);
            started = false;
        }
        return false;
    }

    bool Active()
    {
        return started && requested.load() && phase.load() == Held;
    }

    bool Renew()
    {
        if (!Active())
            return false;
        const auto now = Now();
        if (!now)
            return false;
        deadline = now + 3500;
        return true;
    }

    bool Acquire()
    {
        if (!started || ready.load() != 1)
            return false;
        if (Active())
            return Renew();
        if (!WaitForRelease())
            return false;
        const auto now = Now();
        if (!now)
            return false;
        deadline = now + 3500;
        requested = true;
        const auto gen = generation.fetch_add(1) + 1;
        for (unsigned i = 0; i < 75; ++i)
        {
            if (processed.load() == gen)
                return Active();
            usleep(20000);
        }
        requested = false; // worker will restore any late acquisition
        return false;
    }

    bool Release()
    {
        if (!started)
            return true;
        if (ready.load() != 1)
            return phase.load() == Idle || phase.load() == Failed;
        requested = false;
        const auto gen = generation.fetch_add(1) + 1;
        for (unsigned i = 0; i < 100; ++i)
        {
            if (processed.load() == gen && (phase.load() == Idle || phase.load() == Failed))
                return true;
            usleep(20000);
        }
        return false;
    }

    bool Stop()
    {
        if (!started)
            return true;
        if (!Release())
            return false;
        stop = true;
        pthread_join(worker, nullptr);
        started = false;
        return true;
    }
}
