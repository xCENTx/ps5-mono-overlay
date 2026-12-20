/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * Modifications Copyright (C) 2026 erickdavestech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "commonfps_shellui.hpp"
#include "common_fps/shellui_stage.hpp"

#include <cstdio>
#include <unistd.h>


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

namespace {

constexpr const char* kMarker = "/data/NightFyreOverlay-v1/runtime/renderer.pid";
constexpr const char* kLog =
    "/data/NightFyreOverlay-v1/logs/renderer.log";

bool write_online_marker() {
    char marker[32];
    const int count = std::snprintf(marker, sizeof(marker), "%d\n", getpid());
    return count > 0 && static_cast<std::size_t>(count) < sizeof(marker) &&
        pbz_io_write_record(kMarker, marker, static_cast<std::size_t>(count));
}

[[noreturn]] void park_renderer_failure(const char* stage) {
    pbz_io_log(kLog,
        "renderer parked stage=%s injected_thread_return=disabled", stage);

    /*
     * Returning an injected ShellUI ELF thread can destabilize the console.
     * A compatibility or socket failure therefore remains inert and resident
     * instead of returning through the loader. The v1.2.1 renderer preserves that proven
     * lifecycle and patches a native hook only while ShellUI is stopped.
     */
    for (;;)
        usleep(1000000);
}

} // namespace

namespace common_fps::ps5::shellui {

void record_stage(const char* stage) noexcept {
    char record[80];
    const int count = std::snprintf(record, sizeof(record), "%d %.47s\n", getpid(), stage);
    if (count > 0 && static_cast<std::size_t>(count) < sizeof(record))
        (void)pbz_io_write_record(kShellUiStagePath, record, static_cast<std::size_t>(count));
}

} // namespace common_fps::ps5::shellui

#if defined(COMMON_FPS_TEST23_PARK_BEFORE_RUNTIME)
extern "C" {
/*
 * Keep the complete renderer reachable in this diagnostic ELF so its image,
 * imports and relocations remain representative of TEST22. The exported
 * volatile gate is initialized to zero and is never changed by the controller;
 * therefore hardware executes only the pre-runtime park branch. Keeping a
 * runtime-selectable branch prevents --gc-sections from reducing TEST23 to a
 * different minimal payload.
 */
__attribute__((used, visibility("default")))
volatile int common_fps_test23_runtime_gate = 0;
}
#endif

extern "C" __attribute__((noreturn, visibility("default")))
void* elf_main(void* payload_args) {
    using namespace common_fps::ps5::shellui;

    /* A shared renderer does not start the PS5 payload CRT in SceShellUI. */
    // The PBZ DSO receives its private FD boot record, not payload CRT args.
    if (!pbz_fd_bridge_init(payload_args))
        park_renderer_failure("fd_bridge_boot");
    // Init does not clear a grant if this thread is scheduled late.
    while (!pbz_runtime_start_allowed())
        usleep(1000);

    record_stage("entry");

    constexpr char banner[] = "NightFyre Overlay resident host v1\n";
    (void)pbz_io_write_record(kLog, banner, sizeof(banner) - 1U);

#if defined(COMMON_FPS_TEST23_PARK_BEFORE_RUNTIME)
    if (common_fps_test23_runtime_gate == 0) {
        /*
         * Prove that elf_main was entered, then remain resident without any
         * Mono/PUI lookup, Application.Update patch, GC handle, socket, bind,
         * recv or widget-tree operation. Returning this injected thread is
         * permanently forbidden by the TEST8 KP result.
         */
        write_online_marker();
        park_renderer_failure("test23_pre_runtime");
    }
#endif

    bool runtime_ready = false;
    for (int attempt = 0; attempt < 60; ++attempt) {
        if (initialize_runtime()) {
            runtime_ready = true;
            break;
        }
        usleep(1000000);
    }

    if (!runtime_ready)
        park_renderer_failure("runtime");

    record_stage("runtime_ready");

    if (!initialize_receiver())
        park_renderer_failure("channel");

    record_stage("channel_start");

    if (!write_online_marker())
        record_stage("marker_write_failed");
    run_receiver_loop();

    __builtin_unreachable();
}
