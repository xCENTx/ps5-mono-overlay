/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstdint>
#include <cstddef>
#include <csignal>
#include <sys/wait.h>
#include <sys/types.h>

namespace common_fps::ps5 {

/*
 * Call a function while the target is already ptrace-attached. The remote
 * bootstrap must execute INT3 before returning. Match the hardware-stable
 * v1.0.0 pt_call2 contract by preserving the stopped target thread's RSP and
 * RBP; the original register set is restored before this function returns.
 */
[[nodiscard]] long call_until_breakpoint_on_target_stack(
    pid_t pid,
    std::uintptr_t address,
    std::uint64_t arg0 = 0,
    std::uint64_t arg1 = 0,
    std::uint64_t arg2 = 0,
    std::uint64_t arg3 = 0,
    std::uint64_t arg4 = 0,
    std::uint64_t arg5 = 0) noexcept;


struct PbzStagerCall {
    int wait_status = -1;
    int saved_errno = 0;
    std::uintptr_t stopped_rip = 0;
    bool expected_trap = false;
    bool registers_restored = false;
    bool normal_detach_allowed = false;
};
inline bool pbz_unique_stager_int3(const std::uint8_t* bytes, std::size_t size,
                                  std::size_t& offset) noexcept {
    if (!bytes || !size) return false;
    unsigned count = 0;
    for (std::size_t i = 0; i < size; ++i)
        if (bytes[i] == 0xcc) { offset = i; ++count; }
    return count == 1;
}
inline bool pbz_expected_stager_stop(int status, std::uintptr_t rip,
                                    std::uintptr_t expected) noexcept {
    return WIFSTOPPED(status) && WSTOPSIG(status) == SIGTRAP && rip == expected;
}
[[nodiscard]] PbzStagerCall pbz_call_checked_stager(pid_t pid,
    std::uintptr_t entry, std::uintptr_t expected_rip, std::uint64_t argument) noexcept;
} // namespace common_fps::ps5
