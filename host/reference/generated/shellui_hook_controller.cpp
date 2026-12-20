/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * Modifications Copyright (C) 2026 khalifa007 (SimpleFPS)
 * Modifications Copyright (C) 2026 erickdavestech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "shellui_hook_controller.hpp"
#include "common_fps/shellui_access.hpp"

#include "stable_sampler/proc_rw_v960.hpp"

#include <array>
#include <sys/wait.h>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <sys/mman.h>

extern "C" {
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include "pt.h"
}


// PBZ-local diagnostics: bounded files and at most 16 stderr failures per TU.
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <unistd.h>
#include "pbz-fd-bridge.hpp"

namespace {
constexpr long kPbzLogLimit = 8192;
unsigned pbz_io_error_count = 0;

void pbz_io_error(const char* operation, const char* path, int error) noexcept {
    if (__atomic_fetch_add(&pbz_io_error_count, 1U, __ATOMIC_RELAXED) >= 16U)
        return;
    const int saved_errno = errno;
    char message[256];
    const int size = std::snprintf(message, sizeof(message),
        "PBZ IO operation=%s path=%s errno=%d\n", operation, path, error);
    if (size > 0) {
        const std::size_t count = static_cast<std::size_t>(size) < sizeof(message)
            ? static_cast<std::size_t>(size) : sizeof(message) - 1U;
        (void)::write(STDERR_FILENO, message, count);
    }
    errno = saved_errno;
}

bool pbz_io_close(FILE* fp, const char* path) noexcept {
    if (std::fclose(fp) == 0)
        return true;
    pbz_io_error("close", path, errno);
    return false;
}

bool pbz_io_write_record(const char* path, const void* data,
                         std::size_t size) noexcept {
    FILE* fp = pbz_fopen(path, "wb");
    if (!fp) {
        pbz_io_error("open-write", path, errno);
        return false;
    }
    bool complete = true;
    if (std::fwrite(data, 1, size, fp) != size) {
        pbz_io_error("write", path, errno);
        complete = false;
    }
    if (std::fflush(fp) != 0) {
        pbz_io_error("flush", path, errno);
        complete = false;
    }
    const bool closed = pbz_io_close(fp, path);
    return complete && closed;
}

bool pbz_io_publish(const char* temporary_path, const char* final_path,
                    const void* data, std::size_t size) noexcept {
    if (!pbz_io_write_record(temporary_path, data, size)) {
        (void)pbz_unlink(temporary_path);
        return false;
    }
    if (pbz_rename(temporary_path, final_path) != 0) {
        pbz_io_error("rename", final_path, errno);
        (void)pbz_unlink(temporary_path);
        return false;
    }
    return true;
}

void pbz_io_vlog(const char* path, const char* format, va_list arguments) noexcept {
    char line[512];
    const int formatted = std::vsnprintf(line, sizeof(line) - 1U, format, arguments);
    if (formatted < 0) {
        pbz_io_error("format-log", path, errno);
        return;
    }
    std::size_t count = static_cast<std::size_t>(formatted);
    if (count >= sizeof(line) - 1U)
        count = sizeof(line) - 2U;
    if (count == 0 || line[count - 1U] != '\n')
        line[count++] = '\n';

    FILE* fp = pbz_fopen(path, "ab");
    if (!fp) {
        pbz_io_error("open-log", path, errno);
        return;
    }
    if (std::fseek(fp, 0, SEEK_END) != 0) {
        pbz_io_error("seek-log", path, errno);
        (void)pbz_io_close(fp, path);
        return;
    }
    const long current = std::ftell(fp);
    if (current < 0) {
        pbz_io_error("tell-log", path, errno);
        (void)pbz_io_close(fp, path);
        return;
    }
    if (current > kPbzLogLimit - static_cast<long>(count)) {
        if (!pbz_io_close(fp, path))
            return;
        fp = pbz_fopen(path, "wb");
        if (!fp) {
            pbz_io_error("rotate-log", path, errno);
            return;
        }
    }
    if (std::fwrite(line, 1, count, fp) != count)
        pbz_io_error("write-log", path, errno);
    if (std::fflush(fp) != 0)
        pbz_io_error("flush-log", path, errno);
    (void)pbz_io_close(fp, path);
}

void pbz_io_log(const char* path, const char* format, ...) noexcept {
    va_list arguments;
    va_start(arguments, format);
    pbz_io_vlog(path, format, arguments);
    va_end(arguments);
}
} // namespace

namespace common_fps::ps5 {
namespace {

constexpr std::uint64_t kPtraceAuthId = 0x4800000000010003ULL;
constexpr std::uint64_t kPs5CodePageSize = 0x4000ULL;

template <typename T>
bool read_exact_file(const char* path, T& value) noexcept {
    FILE* fp = pbz_fopen(path, "rb");
    if (!fp) {
        if (errno != ENOENT)
            pbz_io_error("open-read", path, errno);
        return false;
    }
    const std::size_t count = std::fread(&value, 1, sizeof(value), fp);
    const int trailing = std::fgetc(fp);
    const bool read_error = std::ferror(fp) != 0;
    if (read_error)
        pbz_io_error("read", path, errno);
    const bool closed = pbz_io_close(fp, path);
    return count == sizeof(value) && trailing == EOF && !read_error && closed;
}

template <typename T>
bool write_exact_file_atomic(
    const char* temporary_path,
    const char* final_path,
    const T& value) noexcept {

    return pbz_io_publish(temporary_path, final_path, &value, sizeof(value));
}

void write_ack(
    const ShellUiHookRequest& request,
    const ShellUiHookPatchReport& report) noexcept {

    ShellUiHookAck ack{};
    ack.pid = request.pid;
    ack.nonce = request.nonce;
    ack.status = static_cast<std::int32_t>(report.status);
    ack.read_rc = report.read_rc;
    ack.write_rc = report.write_rc;
    ack.verified = report.verified ? 1U : 0U;
    ack.restored = report.restored ? 1U : 0U;
    ack.detached = report.detached ? 1U : 0U;
    ack.auth_restored = report.auth_restored ? 1U : 0U;
    ack.phase = static_cast<std::uint8_t>(
        report.probe
            ? ShellUiHookAckPhase::Probe
            : (report.main_thread_guard
                ? ShellUiHookAckPhase::MainThreadGuard
                : ShellUiHookAckPhase::Patch));
    std::memcpy(
        ack.observed,
        report.observed.data(),
        report.observed.size());
    ack.checksum = shellui_hook_ack_checksum(ack);
    (void)write_exact_file_atomic(
        kShellUiHookAckTempPath,
        kShellUiHookAckPath,
        ack);
}

} // namespace

void clear_shellui_hook_protocol_files() noexcept {
    (void)pbz_unlink(kShellUiHookRequestPath);
    (void)pbz_unlink(kShellUiHookRequestTempPath);
    (void)pbz_unlink(kShellUiHookAckPath);
    (void)pbz_unlink(kShellUiHookAckTempPath);
}

ShellUiHookPollResult poll_and_apply_shellui_hook(
    pid_t shellui_pid,
    ShellUiHookPatchReport& report) noexcept {

    report = {};
    ShellUiHookRequest request{};
    if (!read_exact_file(kShellUiHookRequestPath, request))
        return ShellUiHookPollResult::NoRequest;

    /* Consume one complete request; short files are retried on the next poll. */
    (void)pbz_unlink(kShellUiHookRequestPath);

    report.sdk_version = stable_sampler::firmware_sdk_version();
    report.method_address = request.method_address;
    report.displaced_size = request.displaced_size;

    report.probe = shellui_hook_request_is_probe(request);
    report.main_thread_guard =
        shellui_hook_request_is_main_thread_guard(request);
    const bool valid = report.probe
        ? shellui_hook_probe_request_is_valid(request, shellui_pid)
        : (report.main_thread_guard
            ? shellui_main_thread_guard_request_is_valid(
                request, shellui_pid)
            : shellui_hook_request_is_valid(request, shellui_pid));
    if (!valid) {
        report.status = ShellUiHookStatus::InvalidRequest;
        write_ack(request, report);
        return ShellUiHookPollResult::Failed;
    }

    report.eta_chain =
        !report.probe &&
        !report.main_thread_guard &&
        shellui_hook_is_eta_chain(request);
    ShellUiHookBackend backend = report.probe
        ? shellui_hook_probe_backend(report.sdk_version)
        : (report.main_thread_guard
            ? shellui_main_thread_guard_backend(report.sdk_version)
            : shellui_hook_backend(report.sdk_version, report.eta_chain));
    if (backend == ShellUiHookBackend::Unsupported) {
        report.status = ShellUiHookStatus::UnsupportedFirmware;
        write_ack(request, report);
        return ShellUiHookPollResult::Failed;
    }

    report.backend = backend == ShellUiHookBackend::Mdbg ? "mdbg" : "ptrace-io";

    const auto read_target = [&](void* destination, std::size_t size) {
        const auto result=shellui_try_access(backend,[&](ShellUiHookBackend method){
            return method==ShellUiHookBackend::Mdbg
                ?mdbg_copyout(shellui_pid,static_cast<intptr_t>(request.method_address),destination,size)
                :pt_copyout(shellui_pid,static_cast<intptr_t>(request.method_address),destination,size);
        });
        if(!result.rc&&backend!=result.backend){backend=result.backend;report.backend=backend==ShellUiHookBackend::Mdbg?"mdbg":"ptrace-io";}
        return result.rc;
    };
    const auto write_target = [&](const std::uint8_t* bytes) {
        /*
         * Try the access method that actually read this stopped JIT entry,
         * then the alternative. If RX protection prevents both writes, use
         * the loader SDK's checked protection operation and restore RX.
         * Firmware numbers select an initial preference, never authorize bytes.
         */
        const std::size_t offset=shellui_hook_write_offset(request);
        const std::size_t size=shellui_hook_write_size(request);
        const intptr_t address =
            static_cast<intptr_t>(request.method_address + offset);

        const auto copy=[&](ShellUiHookBackend method){return method==ShellUiHookBackend::Mdbg
            ?mdbg_copyin(shellui_pid,bytes+offset,address,size):pt_copyin(shellui_pid,bytes+offset,address,size);};
        auto result=shellui_try_access(backend,copy);
        if(!result.rc){backend=result.backend;report.backend=backend==ShellUiHookBackend::Mdbg?"mdbg":"ptrace-io";return 0;}
        {
            const std::uint64_t page_start =
                request.method_address & ~(kPs5CodePageSize - 1ULL);
            const std::uint64_t page_end =
                (request.method_address + offset + size + (kPs5CodePageSize - 1ULL)) &
                ~(kPs5CodePageSize - 1ULL);
            const std::size_t prot_len =
                static_cast<std::size_t>(page_end - page_start);

            if (kernel_mprotect(
                    shellui_pid,
                    static_cast<intptr_t>(page_start),
                    prot_len,
                    PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
                return -1000;
            }

            result=shellui_try_access(backend,copy);
            const int rc=result.rc;
            if(!rc){backend=result.backend;report.backend=backend==ShellUiHookBackend::Mdbg?"mdbg-rwx":"ptrace-io-rwx";}

            const int restore_prot_rc = kernel_mprotect(
                shellui_pid,
                static_cast<intptr_t>(page_start),
                prot_len,
                PROT_READ | PROT_EXEC);
            if (restore_prot_rc != 0)
                return -1001;
            return rc;
        }

    };

    const pid_t self = getpid();
    const std::uint64_t original_auth = kernel_get_ucred_authid(self);
    if (original_auth == 0 ||
        kernel_set_ucred_authid(self, kPtraceAuthId) != 0) {
        report.status = ShellUiHookStatus::AuthFailure;
        write_ack(request, report);
        return ShellUiHookPollResult::Failed;
    }

    bool attached = false;
    bool patch_applied = false;
    bool pbz_trace_quarantine = false;
    std::array<std::uint8_t, kShellUiHookPatchSize> observed{};
    std::array<std::uint8_t, kShellUiHookPatchSize> verified{};

    const int pbz_attach_rc = pt_attach(shellui_pid);
    const int pbz_attach_errno = pbz_attach_rc != 0 ? errno : 0;
    bool pbz_attach_recovered = false;
    if (pbz_attach_rc != 0) {
        int regs_rc = -1, regs_errno = 0;
        int cleanup_rc = -1, cleanup_errno = 0;
        int resume_rc = -1, resume_errno = 0;
        int remaining_rc = -1, remaining_errno = 0;
        bool cleanup_attempted = false;
        if (pbz_attach_errno == ECHILD) {
            // PT_ATTACH may have succeeded before its waitpid reported ECHILD.
            // Stopped trace access is evidence; errno alone is not.
            reg stopped{};
            regs_rc = pt_getregs(shellui_pid, &stopped);
            regs_errno = regs_rc != 0 ? errno : 0;
            pbz_attach_recovered = regs_rc == 0;
            if (!pbz_attach_recovered && (regs_rc == EBUSY || regs_errno == EBUSY)) {
                const int stop_rc = kill(shellui_pid, SIGSTOP);
                std::fprintf(stderr, "PBZ completing attach stop pid=%d signal_rc=%d errno=%d\\n",
                    shellui_pid, stop_rc, stop_rc ? errno : 0);
                if (stop_rc == 0) {
                    for (unsigned attempt = 0; attempt < 100; ++attempt) {
                        int wait_status = 0;
                        (void)waitpid(shellui_pid, &wait_status, WNOHANG);
                        stopped = {};
                        regs_rc = pt_getregs(shellui_pid, &stopped);
                        regs_errno = regs_rc != 0 ? errno : 0;
                        if (regs_rc == 0 && stopped.r_rip >= 0x10000 && stopped.r_rsp >= 0x10000) {
                            pbz_attach_recovered = true;
                            break;
                        }
                        usleep(10000);
                    }
                    if (!pbz_attach_recovered) (void)kill(shellui_pid, SIGCONT);
                }
            }
            if (!pbz_attach_recovered) {
                cleanup_attempted = true;
                cleanup_rc = pt_detach(shellui_pid, 0);
                cleanup_errno = cleanup_rc != 0 ? errno : 0;
                report.detached = cleanup_rc == 0;
                if (report.detached) {
                    resume_rc = kill(shellui_pid, SIGCONT);
                    resume_errno = resume_rc != 0 ? errno : 0;
                } else {
                    reg remaining{};
                    remaining_rc = pt_getregs(shellui_pid, &remaining);
                    remaining_errno = remaining_rc != 0 ? errno : 0;
                    pbz_trace_quarantine = remaining_rc == 0;
                }
            }
        }
        std::fprintf(stderr,
            "PBZ hook attach pid=%d phase=%s rc=%d errno=%d recovered=%d regs=%d/%d cleanup_attempted=%d detach=%d/%d resume=%d/%d remaining_trace=%d/%d\n",
            shellui_pid, report.probe ? "probe" : "patch", pbz_attach_rc,
            pbz_attach_errno, pbz_attach_recovered ? 1 : 0, regs_rc, regs_errno,
            cleanup_attempted ? 1 : 0, cleanup_rc, cleanup_errno,
            resume_rc, resume_errno, remaining_rc, remaining_errno);
    }
    if (pbz_attach_rc != 0 && !pbz_attach_recovered) {
        report.status = ShellUiHookStatus::AttachFailure;
    } else {
        attached = true;
        report.read_rc = read_target(observed.data(), observed.size());

        if (report.probe) {
            if (report.read_rc == 0) {
                report.observed = observed;
                report.eta_chain =
                    std::memcmp(
                        observed.data(),
                        kShellUiAbsoluteJumpPrefix,
                        sizeof(kShellUiAbsoluteJumpPrefix)) == 0;
                report.expected_matched = true;
                report.verified = true;
                report.status = ShellUiHookStatus::Success;
            } else {
                report.status = ShellUiHookStatus::ExpectedBytesMismatch;
            }
        } else if (report.read_rc != 0 ||
            std::memcmp(
                observed.data(),
                request.expected,
                observed.size()) != 0) {
            report.status = ShellUiHookStatus::ExpectedBytesMismatch;
        } else {
            report.expected_matched = true;
            report.write_rc = write_target(request.desired);

            const int verify_rc = read_target(verified.data(), verified.size());
            report.verified = verify_rc == 0 &&
                std::memcmp(
                    verified.data(),
                    request.desired,
                    verified.size()) == 0;
            if (report.verified && report.write_rc == 0) {
                patch_applied = true;
                report.status = ShellUiHookStatus::Success;
            } else {
                report.status = report.write_rc == 0
                    ? ShellUiHookStatus::VerifyFailure
                    : ShellUiHookStatus::WriteFailure;

                const bool still_original = verify_rc == 0 &&
                    std::memcmp(
                        verified.data(),
                        request.expected,
                        verified.size()) == 0;
                if (still_original) {
                    report.restored = true;
                } else {
                    const int restore_rc = write_target(request.expected);
                    std::array<std::uint8_t, kShellUiHookPatchSize>
                        restore_check{};
                    report.restored = restore_rc == 0 &&
                        read_target(restore_check.data(), restore_check.size()) == 0 &&
                        std::memcmp(
                            restore_check.data(),
                            request.expected,
                            restore_check.size()) == 0;
                }
            }
        }
    }

    if (attached) {
        report.detached = pt_detach(shellui_pid, 0) == 0;
        const int detach_errno = report.detached ? 0 : errno;
        if (report.detached) {
            (void)kill(shellui_pid, SIGCONT);
        } else {
            reg remaining{};
            const int remaining_rc = pt_getregs(shellui_pid, &remaining);
            const int remaining_errno = remaining_rc != 0 ? errno : 0;
            pbz_trace_quarantine = remaining_rc == 0;
            std::fprintf(stderr,
                "PBZ hook detach failed pid=%d errno=%d remaining_trace=%d/%d\n",
                shellui_pid, detach_errno, remaining_rc, remaining_errno);
        }
        if (!report.detached && patch_applied)
            report.status = ShellUiHookStatus::DetachFailure;
    }

    if (kernel_set_ucred_authid(self, original_auth) == 0) {
        report.auth_restored =
            kernel_get_ucred_authid(self) == original_auth;
    }
    if (!report.auth_restored && patch_applied)
        report.status = ShellUiHookStatus::AuthRestoreFailure;

    write_ack(request, report);
    if (pbz_trace_quarantine) {
        std::fprintf(stderr,
            "PBZ hook quarantined: stopped trace still held; restart required; auth_restored=%d\n",
            report.auth_restored ? 1 : 0);
        for (;;)
            usleep(1000000);
    }
    return report.status == ShellUiHookStatus::Success
        ? ShellUiHookPollResult::Applied
        : ShellUiHookPollResult::Failed;
}

} // namespace common_fps::ps5
