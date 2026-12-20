#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <sys/types.h>
#include "pbz-paths.h"

inline constexpr std::uint64_t kPbzFdBootMagic = 0x3144465a425047ULL;
inline constexpr std::uint32_t kPbzFdBootVersion = 2;
inline constexpr const char* kPbzDataRoot = PBZ_DATA_DIR;

// Shared launcher/renderer ABI. Descriptor numbers belong to ShellUI.
struct PbzFdBoot {
    std::uint64_t magic = kPbzFdBootMagic;
    std::uint32_t version = kPbzFdBootVersion;
    std::uint32_t size = sizeof(PbzFdBoot);
    std::int32_t root_fd = -1;
    std::int32_t asset_fd[3] = {-1, -1, -1}; // header, tray, selection
    volatile std::uint32_t stage = 1;        // 1 prepared, 2 renderer entered
    volatile std::uint32_t io_errors = 0;
    volatile std::int32_t last_errno = 0;
    volatile std::uint32_t last_operation = 0; // 1 fopen, 2 rename, 3 unlink, 4 asset URI
    char last_path[96] = {};
    volatile std::uint32_t runtime_start = 0;
};
static_assert(offsetof(PbzFdBoot, stage) == 32);
static_assert(offsetof(PbzFdBoot, last_path) == 48);
static_assert(offsetof(PbzFdBoot, runtime_start) == 144);
static_assert(sizeof(PbzFdBoot) == 152);

bool pbz_fd_bridge_init(void* boot) noexcept;
bool pbz_runtime_start_allowed() noexcept;
FILE* pbz_fopen(const char* path, const char* mode) noexcept;
int pbz_rename(const char* from, const char* to) noexcept;
int pbz_unlink(const char* path) noexcept;
bool pbz_asset_uri(const char* name, char* uri, std::size_t capacity) noexcept;

#if !defined(PBZ_FD_BRIDGE_RENDERER)
struct PbzFdTransfer {
    std::uintptr_t remote_boot = 0;
    PbzFdBoot boot{};
};
// Caller already holds the existing ptrace attachment and debug credentials.
bool pbz_fd_transfer_to_shellui(pid_t target, PbzFdTransfer& transfer) noexcept;
bool pbz_fd_grant_runtime(pid_t target, const PbzFdTransfer& transfer) noexcept;
// Preserve resources once a renderer thread may have started.
void pbz_fd_transfer_release(pid_t target, PbzFdTransfer& transfer,
                             bool renderer_may_be_live) noexcept;
#endif
