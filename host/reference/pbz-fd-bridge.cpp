#include "pbz-fd-bridge.hpp"
#include "pbz-syscall.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(PBZ_FD_BRIDGE_RENDERER)
namespace {
int root_fd = -1;
int asset_fd[3] = {-1, -1, -1};
PbzFdBoot* runtime_boot = nullptr;

// nullptr means an ordinary, non-PBZ path. Invalid PBZ paths fail explicitly.
const char* relative_path(const char* path) noexcept {
    constexpr char prefix[] = "/data/NightFyreOverlay-v1/";
    return path && std::strncmp(path, prefix, sizeof(prefix) - 1U) == 0
        ? path + sizeof(prefix) - 1U : nullptr;
}

bool valid_relative(const char* path) noexcept {
    if (!path || !*path || *path == '/')
        return false;
    for (const char* part = path; *part;) {
        const char* end = part;
        while (*end && *end != '/') ++end;
        const auto length = end - part;
        if (!length || (length == 1 && part[0] == '.') ||
            (length == 2 && part[0] == '.' && part[1] == '.'))
            return false;
        if (!*end) return true;
        part = end + 1;
        if (!*part) return false;
    }
    return false;
}

void record_error(std::uint32_t operation, const char* path) noexcept {
    if (!runtime_boot) return;
    const int error = errno;
    runtime_boot->last_errno = error;
    runtime_boot->last_operation = operation;
    if (path) {
        std::size_t i = 0;
        for (; path[i] && i + 1U < sizeof(runtime_boot->last_path); ++i)
            runtime_boot->last_path[i] = path[i];
        runtime_boot->last_path[i] = 0;
    }
    __atomic_fetch_add(&runtime_boot->io_errors, 1U, __ATOMIC_RELAXED);
    errno = error;
}

bool valid_root_path(const char* path, std::uint32_t operation) noexcept {
    if (root_fd < 0 || !valid_relative(path)) {
        errno = root_fd < 0 ? EBADF : EINVAL;
        record_error(operation, path);
        return false;
    }
    return true;
}
} // namespace

bool pbz_fd_bridge_init(void* argument) noexcept {
    auto* boot = static_cast<PbzFdBoot*>(argument);
    // Only primitive memory operations precede the first file/runtime call.
    if (!boot || boot->magic != kPbzFdBootMagic ||
        boot->version != kPbzFdBootVersion || boot->size != sizeof(PbzFdBoot) ||
        boot->root_fd < 0 || boot->asset_fd[0] < 0 ||
        boot->asset_fd[1] < 0 || boot->asset_fd[2] < 0)
        return false;
    runtime_boot = boot;
    root_fd = boot->root_fd;
    for (int i = 0; i < 3; ++i) asset_fd[i] = boot->asset_fd[i];
    boot->stage = 2;
    return true;
}

bool pbz_runtime_start_allowed() noexcept {
    return runtime_boot &&
        __atomic_load_n(&runtime_boot->runtime_start, __ATOMIC_ACQUIRE) == 1U;
}

FILE* pbz_fopen(const char* path, const char* mode) noexcept {
    const char* relative = relative_path(path);
    if (!relative) return std::fopen(path, mode);
    if (!valid_root_path(relative, 1)) return nullptr;
    int flags;
    if (!mode || !*mode) { errno = EINVAL; record_error(1, path); return nullptr; }
    switch (mode[0]) {
    case 'r': flags = O_RDONLY; break;
    case 'w': flags = O_WRONLY | O_CREAT | O_TRUNC; break;
    case 'a': flags = O_WRONLY | O_CREAT | O_APPEND; break;
    default: errno = EINVAL; record_error(1, path); return nullptr;
    }
    if (std::strchr(mode, '+')) flags = (flags & ~O_ACCMODE) | O_RDWR;
    if (std::strchr(mode, 'x')) flags |= O_EXCL;
    flags |= O_CLOEXEC | O_NOFOLLOW;
    const int fd = pbz_sys::openat(root_fd, relative, flags, 0666);
    if (fd < 0) { record_error(1, path); return nullptr; }
    FILE* stream = fdopen(fd, mode);
    if (!stream) {
        const int error = errno;
        (void)close(fd);
        errno = error;
        record_error(1, path);
    }
    return stream;
}

int pbz_rename(const char* from, const char* to) noexcept {
    const char* a = relative_path(from);
    const char* b = relative_path(to);
    if (!a && !b) return std::rename(from, to);
    if (!a || !b) { errno = EXDEV; record_error(2, from); return -1; }
    if (!valid_root_path(a, 2) || !valid_root_path(b, 2)) return -1;
    const int rc = pbz_sys::renameat(root_fd, a, root_fd, b);
    if (rc) record_error(2, from);
    return rc;
}

int pbz_unlink(const char* path) noexcept {
    const char* relative = relative_path(path);
    if (!relative) return unlink(path);
    if (!valid_root_path(relative, 3)) return -1;
    const int rc = pbz_sys::unlinkat(root_fd, relative, 0);
    if (rc) record_error(3, path);
    return rc;
}

bool pbz_asset_uri(const char* name, char* uri, std::size_t capacity) noexcept {
    int index = -1;
    if (name && std::strcmp(name, "header") == 0) index = 0;
    if (name && std::strcmp(name, "tray") == 0) index = 1;
    if (name && std::strcmp(name, "selection") == 0) index = 2;
    if (index < 0 || !uri || !capacity || asset_fd[index] < 0) {
        errno = EINVAL; record_error(4, name); return false;
    }
    if (lseek(asset_fd[index], 0, SEEK_SET) < 0) {
        record_error(4, name); return false;
    }
    const int count = std::snprintf(uri, capacity, "file:///dev/fd/%d", asset_fd[index]);
    if (count < 0 || static_cast<std::size_t>(count) >= capacity) {
        errno = ENAMETOOLONG; record_error(4, name); return false;
    }
    return true;
}

#else

#include "generated/assets.h"
#include <sys/mman.h>
extern "C" {
#include "pt.h"
}

namespace {
void host_error(const char* operation) noexcept {
    std::fprintf(stderr, "PBZ fd bridge failed operation=%s errno=%d\n", operation, errno);
}

bool stage_asset(int directory, const char* name, const unsigned char* bytes,
                 std::size_t size) noexcept {
    char temporary[80], final[80];
    std::snprintf(temporary, sizeof(temporary), "assets/%s.png.tmp", name);
    std::snprintf(final, sizeof(final), "assets/%s.png", name);
    const int fd = pbz_sys::openat(directory, temporary, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0666);
    if (fd < 0) return false;
    std::size_t written = 0;
    bool okay = true;
    while (written < size) {
        const ssize_t count = write(fd, bytes + written, size - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { okay = false; break; }
        written += static_cast<std::size_t>(count);
    }
    if (close(fd) != 0) okay = false;
    if (okay && pbz_sys::renameat(directory, temporary, directory, final) != 0) okay = false;
    if (!okay) (void)pbz_sys::unlinkat(directory, temporary, 0);
    return okay;
}
} // namespace

bool pbz_fd_bridge_init(void*) noexcept { return true; }
bool pbz_runtime_start_allowed() noexcept { return false; }
FILE* pbz_fopen(const char* path, const char* mode) noexcept { return std::fopen(path, mode); }
int pbz_rename(const char* from, const char* to) noexcept { return std::rename(from, to); }
int pbz_unlink(const char* path) noexcept { return unlink(path); }
bool pbz_asset_uri(const char*, char*, std::size_t) noexcept { errno = ENOTSUP; return false; }

bool pbz_fd_grant_runtime(pid_t target, const PbzFdTransfer& transfer) noexcept {
    if (!transfer.remote_boot) return false;
    const intptr_t address = static_cast<intptr_t>(transfer.remote_boot +
        offsetof(PbzFdBoot, runtime_start));
    const std::uint32_t grant = 1;
    std::uint32_t observed = 0;
    if (pt_copyin(target, &grant, address, sizeof(grant)) != 0 ||
        pt_copyout(target, address, &observed, sizeof(observed)) != 0 ||
        observed != grant) {
        host_error("runtime-grant");
        return false;
    }
    return true;
}

void pbz_fd_transfer_release(pid_t target, PbzFdTransfer& transfer,
                             bool renderer_may_be_live) noexcept {
    if (renderer_may_be_live) return;
    for (int& fd : transfer.boot.asset_fd) {
        if (fd >= 0) (void)pt_close(target, fd);
        fd = -1;
    }
    if (transfer.boot.root_fd >= 0) (void)pt_close(target, transfer.boot.root_fd);
    transfer.boot.root_fd = -1;
    if (transfer.remote_boot)
        (void)pt_munmap(target, static_cast<intptr_t>(transfer.remote_boot), sizeof(PbzFdBoot));
    transfer.remote_boot = 0;
}

bool pbz_fd_transfer_to_shellui(pid_t target, PbzFdTransfer& transfer) noexcept {
    transfer = {};
    const int root = open(kPbzDataRoot, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) { host_error("open-root"); return false; }
    bool okay = stage_asset(root, "header", pbz_header, sizeof(pbz_header)) &&
        stage_asset(root, "tray", pbz_tray, sizeof(pbz_tray)) &&
        stage_asset(root, "selection", pbz_selection, sizeof(pbz_selection));
    if (!okay) host_error("stage-assets");
    int files[3] = {-1, -1, -1};
    const char* names[3] = {"assets/header.png", "assets/tray.png", "assets/selection.png"};
    if (okay) {
        transfer.boot.root_fd = pt_rdup(target, getpid(), root);
        okay = transfer.boot.root_fd >= 0;
        if (!okay) host_error("rdup-root");
    }
    for (int i = 0; i < 3 && okay; ++i) {
        files[i] = pbz_sys::openat(root, names[i], O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (files[i] < 0) { host_error("open-asset"); okay = false; break; }
        transfer.boot.asset_fd[i] = pt_rdup(target, getpid(), files[i]);
        if (transfer.boot.asset_fd[i] < 0) { host_error("rdup-asset"); okay = false; }
    }
    for (int fd : files) if (fd >= 0) (void)close(fd);
    (void)close(root);
    if (okay) {
        const intptr_t memory = pt_mmap(target, 0, sizeof(PbzFdBoot),
            PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
        if (memory <= 0) { host_error("mmap-boot"); okay = false; }
        else {
            transfer.remote_boot = static_cast<std::uintptr_t>(memory);
            if (pt_copyin(target, &transfer.boot, memory, sizeof(transfer.boot)) != 0) {
                host_error("copy-boot"); okay = false;
            }
        }
    }
    if (!okay) pbz_fd_transfer_release(target, transfer, false);
    return okay;
}
#endif
