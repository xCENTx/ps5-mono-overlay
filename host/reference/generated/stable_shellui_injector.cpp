/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The control flow is reconstructed from the hardware-proven v0.28b
 * injector.  Ptrace and payload-args primitives come from the pinned GPL
 * ps5-payload-dev/shsrv v0.20 source dependency.
 */

#include "stable_shellui_injector.hpp"
#include "pbz-fd-bridge.hpp"
#include <cstdio>
#include <cerrno>
#include "remote_call.hpp"

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>

extern "C" {
#include <ps5/kernel.h>
#include <ps5/nid.h>
#include "pt.h"

intptr_t commonfps_stable_elfldr_load(pid_t pid, std::uint8_t* elf);
intptr_t commonfps_stable_elfldr_payload_args(pid_t pid);
int commonfps_stable_trace_continue_seen(void);
int commonfps_stable_trace_stop_seen(void);
unsigned commonfps_stable_import_resolved_count(void);
unsigned commonfps_stable_import_unresolved_count(void);
const char* commonfps_stable_first_unresolved(void);
}

namespace common_fps::ps5 {
namespace {

constexpr std::uint64_t kPtraceAuthId = 0x4800000000010003ULL;

using RemotePthreadCreate = int (*)(
    std::uintptr_t*,
    const void*,
    void* (*)(void*),
    void*);

struct RemoteBootstrapFunctions {
    void* debug_out = nullptr;
    void* elf_main = nullptr;
    void* payload_args = nullptr;
    RemotePthreadCreate pthread_create_fn = nullptr;
    int pthread_create_rc = -777;
    std::uint32_t start_thread = 1;
};

static_assert(offsetof(RemoteBootstrapFunctions, elf_main) == 0x08);
static_assert(offsetof(RemoteBootstrapFunctions, payload_args) == 0x10);
static_assert(offsetof(RemoteBootstrapFunctions, pthread_create_fn) == 0x18);
static_assert(offsetof(RemoteBootstrapFunctions, pthread_create_rc) == 0x20);
static_assert(offsetof(RemoteBootstrapFunctions, start_thread) == 0x24);
static_assert(sizeof(RemoteBootstrapFunctions) == 0x28);

extern "C" __attribute__((used, noinline, section(".commonfps_stager.1")))
int commonfps_stable_stager(RemoteBootstrapFunctions* functions) {
    if (functions->start_thread != 0) {
        std::uintptr_t thread = 0;
        functions->pthread_create_rc = functions->pthread_create_fn(
            &thread,
            nullptr,
            reinterpret_cast<void* (*)(void*)>(functions->elf_main),
            functions->payload_args);
    } else {
        /*
         * PARITY TEST25 still exercises the exact target-stack stager call and
         * INT3/register-restore cycle, but this branch performs no remote
         * pthread_create and never enters the mapped renderer.
         */
        functions->pthread_create_rc = kPthreadCreateSkippedRc;
    }

    asm volatile("int3");
    return 0;
}

extern "C" __attribute__((used, noinline, section(".commonfps_stager.2")))
int commonfps_stable_stager_end() {
    return 0;
}

std::size_t stager_size() noexcept {
    const auto begin =
        reinterpret_cast<std::uintptr_t>(&commonfps_stable_stager);
    const auto end =
        reinterpret_cast<std::uintptr_t>(&commonfps_stable_stager_end);
    return end > begin ? static_cast<std::size_t>(end - begin) : 0;
}

std::uintptr_t resolve_remote(pid_t pid, const char* symbol) noexcept {
    char nid[12]{};
    if (!nid_encode(symbol, nid))
        return 0;
    return static_cast<std::uintptr_t>(pt_resolve(pid, nid));
}

} // namespace

StableInjectionResult inject_shellui_stable(
    pid_t shellui_pid,
    const std::uint8_t* renderer_elf,
    std::size_t renderer_size,
    StableInjectionMode mode) noexcept {

    StableInjectionResult result{};
    PbzFdTransfer pbz_fd_transfer{};
    bool pbz_renderer_may_be_live = false;
    bool pbz_detach_allowed = true;
    result.thread_start_requested =
        mode == StableInjectionMode::StartRendererThread;
    if (shellui_pid <= 0 || !renderer_elf || renderer_size < 64)
        return result;

    const pid_t self = getpid();
    const std::uint64_t original_auth = kernel_get_ucred_authid(self);
    if (original_auth == 0)
        return result;

    if (kernel_set_ucred_authid(self, kPtraceAuthId) != 0)
        return result;
    result.auth_changed = true;

    if (pt_attach(shellui_pid) == 0) {
        result.attached = true;

        do {
            const std::uintptr_t pthread_create =
                resolve_remote(shellui_pid, "pthread_create");
            if (pthread_create == 0)
                break;

            const intptr_t entry = commonfps_stable_elfldr_load(
                shellui_pid,
                const_cast<std::uint8_t*>(renderer_elf));

            result.trace_continue_seen =
                commonfps_stable_trace_continue_seen() != 0;
            result.trace_stop_seen =
                commonfps_stable_trace_stop_seen() != 0;
            result.imports_resolved =
                commonfps_stable_import_resolved_count();
            result.imports_unresolved =
                commonfps_stable_import_unresolved_count();
            result.first_unresolved =
                commonfps_stable_first_unresolved();

            if (entry <= 0)
                break;
            result.elf_loaded = true;

            if (!pbz_fd_transfer_to_shellui(shellui_pid, pbz_fd_transfer))
                break;
            const intptr_t payload_args =
                static_cast<intptr_t>(pbz_fd_transfer.remote_boot);
            result.payload_args_ready = true;
            result.pbz_fd_bridge_ready = true;
            result.pbz_boot_address = pbz_fd_transfer.remote_boot;
            std::fprintf(stderr,
                "PBZ fd bridge prepared target=%d boot=0x%llx root_fd=%d assets=%d/%d/%d\n",
                shellui_pid, static_cast<unsigned long long>(result.pbz_boot_address),
                pbz_fd_transfer.boot.root_fd, pbz_fd_transfer.boot.asset_fd[0],
                pbz_fd_transfer.boot.asset_fd[1], pbz_fd_transfer.boot.asset_fd[2]);

            const std::size_t code_size = stager_size();
            std::size_t pbz_trap_offset = 0;
            if (!pbz_unique_stager_int3(
                    reinterpret_cast<const std::uint8_t*>(&commonfps_stable_stager),
                    code_size, pbz_trap_offset)) {
                std::fprintf(stderr, "PBZ stager rejected: unique INT3 required size=%zu\n", code_size);
                break;
            }

            const intptr_t remote_stager = pt_mmap(
                shellui_pid,
                0,
                code_size,
                PROT_READ | PROT_WRITE,
                MAP_ANONYMOUS | MAP_PRIVATE,
                -1,
                0);
            if (remote_stager <= 0)
                break;

            if (kernel_mprotect(
                    shellui_pid,
                    remote_stager,
                    code_size,
                    PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
                break;
            }

            if (pt_copyin(
                    shellui_pid,
                    reinterpret_cast<const void*>(&commonfps_stable_stager),
                    remote_stager,
                    code_size) != 0) {
                break;
            }
            result.remote_stager_ready = true;

            RemoteBootstrapFunctions functions{};
            functions.elf_main = reinterpret_cast<void*>(entry);
            functions.payload_args = reinterpret_cast<void*>(payload_args);
            functions.pthread_create_fn =
                reinterpret_cast<RemotePthreadCreate>(pthread_create);
            functions.start_thread = result.thread_start_requested ? 1U : 0U;

            const intptr_t remote_functions = pt_mmap(
                shellui_pid,
                0,
                sizeof(functions),
                PROT_READ | PROT_WRITE,
                MAP_ANONYMOUS | MAP_PRIVATE,
                -1,
                0);
            if (remote_functions <= 0)
                break;

            if (pt_copyin(
                    shellui_pid,
                    &functions,
                    remote_functions,
                    sizeof(functions)) != 0) {
                break;
            }
            result.remote_functions_ready = true;

            /*
             * Exact v1.0.0 pt_call2 parity: change RIP/arguments while
             * preserving the stopped ShellUI thread's original RSP/RBP.
             * The stager reaches INT3 before it can return.
             */
            result.target_stack_preserved = true;
            // An unreadable call result can still have created a renderer thread.
            pbz_renderer_may_be_live = result.thread_start_requested;
            const auto pbz_call = pbz_call_checked_stager(
                shellui_pid, static_cast<std::uintptr_t>(remote_stager),
                static_cast<std::uintptr_t>(remote_stager) + pbz_trap_offset + 1U,
                static_cast<std::uint64_t>(remote_functions));
            pbz_detach_allowed = pbz_call.normal_detach_allowed;
            result.pbz_expected_trap = pbz_call.expected_trap;
            result.pbz_registers_restored = pbz_call.registers_restored;
            std::fprintf(stderr,
                "PBZ stager status=0x%x rip=0x%llx trap=%d regs_restored=%d detach_allowed=%d errno=%d\n",
                pbz_call.wait_status, static_cast<unsigned long long>(pbz_call.stopped_rip),
                pbz_call.expected_trap ? 1 : 0, pbz_call.registers_restored ? 1 : 0,
                pbz_detach_allowed ? 1 : 0, pbz_call.saved_errno);
            if (!pbz_call.expected_trap || !pbz_call.registers_restored)
                break;

            RemoteBootstrapFunctions readback{};
            readback.pthread_create_rc = -777;
            if (pt_copyout(
                    shellui_pid,
                    remote_functions,
                    &readback,
                    sizeof(readback)) == 0 &&
                readback.pthread_create_rc != -777) {
                if (readback.pthread_create_rc != 0 || !result.thread_start_requested)
                    pbz_renderer_may_be_live = false;
                result.bootstrap_started = true;
                result.pthread_create_rc = readback.pthread_create_rc;
                result.pthread_create_ok =
                    result.thread_start_requested &&
                    readback.pthread_create_rc == 0;
                if (result.pthread_create_ok)
                    result.pbz_runtime_granted = pbz_fd_grant_runtime(shellui_pid, pbz_fd_transfer);
                std::fprintf(stderr, "PBZ runtime grant=%d thread_rc=%d boot=0x%llx\n",
                    result.pbz_runtime_granted ? 1 : 0, readback.pthread_create_rc,
                    static_cast<unsigned long long>(result.pbz_boot_address));
            }
        } while (false);

        if (pbz_detach_allowed)
            pbz_fd_transfer_release(shellui_pid, pbz_fd_transfer, pbz_renderer_may_be_live);
        if (!pbz_renderer_may_be_live)
            result.pbz_boot_address = 0;
        if (pbz_detach_allowed)
            result.detached = pt_detach(shellui_pid, 0) == 0;
        if (pbz_detach_allowed && result.detached)
            (void)kill(shellui_pid, SIGCONT);
    } else {
        const int attach_errno = errno;
        std::fprintf(stderr, "PBZ bootstrap attach failed pid=%d errno=%d\n",
            shellui_pid, attach_errno);
    }

    if (kernel_set_ucred_authid(self, original_auth) == 0) {
        result.auth_restored =
            kernel_get_ucred_authid(self) == original_auth;
    }

    if (!pbz_detach_allowed) {
        std::fprintf(stderr,
            "PBZ bootstrap quarantined: unvalidated stop; no grant/detach; restart required; auth_restored=%d\n",
            result.auth_restored ? 1 : 0);
        for (;;)
            usleep(1000000);
    }
    return result;
}

} // namespace common_fps::ps5
