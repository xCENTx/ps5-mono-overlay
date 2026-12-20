/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "remote_call.hpp"

#include <csignal>
#include <cerrno>
#include <unistd.h>
#include <cstring>
#include <machine/reg.h>
#include <sys/wait.h>

extern "C" {
#include "pt.h"
}

namespace common_fps::ps5 {

long call_until_breakpoint_on_target_stack(
    pid_t pid,
    std::uintptr_t address,
    std::uint64_t arg0,
    std::uint64_t arg1,
    std::uint64_t arg2,
    std::uint64_t arg3,
    std::uint64_t arg4,
    std::uint64_t arg5) noexcept {

    if (pid <= 0 || address == 0)
        return -1;

    reg original{};
    reg remote{};

    if (pt_getregs(pid, &original) != 0)
        return -1;

    std::memcpy(&remote, &original, sizeof(remote));
    remote.r_rip = address;
    /*
     * Do not synthesize RSP/RBP here. The working v1.0.0 pt_call2 changes RIP
     * and the argument registers only, so the short stager borrows the stack
     * of the already-stopped ShellUI thread until its INT3. Restoring every
     * original register below makes that temporary use invisible afterwards.
     */
    remote.r_rdi = arg0;
    remote.r_rsi = arg1;
    remote.r_rdx = arg2;
    remote.r_rcx = arg3;
    remote.r_r8 = arg4;
    remote.r_r9 = arg5;

    if (pt_setregs(pid, &remote) != 0)
        return -1;

    if (pt_continue(pid, SIGCONT) != 0) {
        (void)pt_setregs(pid, &original);
        return -1;
    }

    if (waitpid(pid, nullptr, 0) < 0) {
        (void)pt_setregs(pid, &original);
        return -1;
    }

    reg stopped{};
    if (pt_getregs(pid, &stopped) != 0) {
        (void)pt_setregs(pid, &original);
        return -1;
    }

    if (pt_setregs(pid, &original) != 0)
        return -1;

    return static_cast<long>(stopped.r_rax);
}


PbzStagerCall pbz_call_checked_stager(pid_t pid, std::uintptr_t entry,
    std::uintptr_t expected_rip, std::uint64_t argument) noexcept {
    PbzStagerCall result{};
    reg original{}, remote{};
    if (pid <= 0 || !entry || expected_rip <= entry) {
        result.saved_errno = EINVAL;
        return result;
    }
    if (pt_getregs(pid, &original) != 0) {
        result.saved_errno = errno;
        return result;
    }
    std::memcpy(&remote, &original, sizeof(remote));
    remote.r_rip = entry;
    remote.r_rdi = argument;
    if (pt_setregs(pid, &remote) != 0) {
        result.saved_errno = errno;
        result.registers_restored = pt_setregs(pid, &original) == 0;
        result.normal_detach_allowed = result.registers_restored;
        return result;
    }
    if (pt_continue(pid, SIGCONT) != 0) {
        result.saved_errno = errno;
        return result;
    }
    pid_t waited = 0;
    for (unsigned attempt = 0; attempt < 5000; ++attempt) {
        waited = waitpid(pid, &result.wait_status, WNOHANG);
        if (waited == pid) break;
        if (waited < 0 && errno != EINTR) break;
        usleep(1000);
    }
    if (waited != pid) {
        result.saved_errno = waited < 0 ? errno : ETIMEDOUT;
        return result;
    }
    if (!WIFSTOPPED(result.wait_status)) return result;
    reg stopped{};
    if (pt_getregs(pid, &stopped) != 0) {
        result.saved_errno = errno;
        return result;
    }
    result.stopped_rip = stopped.r_rip;
    result.expected_trap = pbz_expected_stager_stop(
        result.wait_status, result.stopped_rip, expected_rip);
    if (!result.expected_trap) return result;
    result.registers_restored = pt_setregs(pid, &original) == 0;
    if (!result.registers_restored) result.saved_errno = errno;
    result.normal_detach_allowed = result.registers_restored;
    return result;
}
} // namespace common_fps::ps5
