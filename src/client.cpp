// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Consumer-side overlay API and resident host coordination.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

// Standalone consumer API. All PUI calls execute in the resident host.
#include "ps5-overlay.hpp"
#include "ClientFrame.hpp"
#include "InputTracker.hpp"
#include "Lifecycle.hpp"
#include "FocusGuard.hpp"
#include "shellui_injector.hpp"
#include "stable_sampler/proc_rw_v960.hpp"
#include "runtime-preflight.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
extern "C"
{
#include <ps5/kernel.h>
}

namespace NF::Overlay
{
    namespace
    {
        // Shared mailbox paths and persistent lifecycle markers.
        constexpr const char* RequestPath = PBZ_RUNTIME_DIR "/request.bin";
        constexpr const char* RequestTemp = PBZ_RUNTIME_DIR "/request.tmp";
        constexpr const char* InputPath = PBZ_RUNTIME_DIR "/input.bin";
        constexpr const char* ResponsePath = PBZ_RUNTIME_DIR "/response.bin";
        constexpr const char* Attempt = PBZ_RUNTIME_DIR "/attempt.lock";
        constexpr const char* AttemptTemp = PBZ_RUNTIME_DIR "/attempt.tmp";
        constexpr const char* Marker = PBZ_RUNTIME_DIR "/renderer.pid";
        constexpr const char* ClientLock = PBZ_RUNTIME_DIR "/client.lock";

        // Consumer state; the resident host owns the actual widgets.
        int lockFd = -1;
        bool connected = false;
        bool visible = false;
        bool inputEnabled = false;
        bool captureEnabled = false;
        bool exitHook = false;
        bool captureOpening = false;
        Client::InputTracker inputTracker;
        std::uint64_t session = 0;
        std::uint64_t sequence = 0;
        std::uint64_t inputRefreshAt = 0;
        Client::Frame frame;
        Wire::Request control;
        Error lastError = Error::None;

        bool Result(Error e)
        {
            lastError = e;
            return e == Error::None;
        }

        std::uint64_t Now()
        {
            timespec t{};
            if (clock_gettime(CLOCK_MONOTONIC, &t) != 0)
                return 0;
            return std::uint64_t(t.tv_sec) * 1000 + std::uint64_t(t.tv_nsec) / 1000000;
        }

        std::uint64_t NewSession()
        {
            timespec a{}, b{};
            if (clock_gettime(CLOCK_MONOTONIC, &a) || clock_gettime(CLOCK_REALTIME, &b))
                return 0;
            const auto x = (std::uint64_t(a.tv_sec) << 32) ^ std::uint64_t(a.tv_nsec) ^
                           (std::uint64_t(b.tv_sec) << 16) ^ std::uint64_t(b.tv_nsec) ^ std::uint64_t(getpid());
            return x ? x : 1;
        }

        void ReleaseClient()
        {
            frame.Cancel();
            connected = visible = inputEnabled = captureEnabled = captureOpening = false;
            inputTracker.Reset();
            inputRefreshAt = 0;
            if (lockFd >= 0)
            {
                close(lockFd);
                lockFd = -1;
            }
        }

        bool Exists(const char* path)
        {
            struct stat info{};
            return lstat(path, &info) == 0 || errno != ENOENT;
        }

        // Write a complete request before publishing it to the host mailbox.
        bool Publish(const Wire::Request& r)
        {
            const int fd = open(RequestTemp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0666);
            if (fd < 0)
                return false;
            // ShellUI accesses this dedicated file through the reference FD bridge.
            if (fchmod(fd, 0666))
            {
                close(fd);
                return false;
            }
            const auto* data = reinterpret_cast<const char*>(&r);
            std::size_t sent = 0;
            while (sent < sizeof r)
            {
                const auto n = write(fd, data + sent, sizeof r - sent);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0)
                {
                    close(fd);
                    return false;
                }
                sent += static_cast<std::size_t>(n);
            }
            if (close(fd))
                return false;
            return std::rename(RequestTemp, RequestPath) == 0;
        }

        template <class T> bool ReadRecord(const char* path, T& r)
        {
            const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
            if (fd < 0)
                return false;
            FILE* fp = fdopen(fd, "rb");
            if (!fp)
            {
                close(fd);
                return false;
            }
            bool ok = std::fread(&r, 1, sizeof r, fp) == sizeof r && std::fgetc(fp) == EOF && !std::ferror(fp);
            if (std::fclose(fp))
                ok = false;
            return ok;
        }

        Lifecycle::Stamp CurrentStamp()
        {
            Lifecycle::Stamp stamp{};
            stamp.bootTag = Lifecycle::BootTag(static_cast<std::uint64_t>(KERNEL_ADDRESS_DATA_BASE));
            stamp.uptimeMs = Now();
            return Lifecycle::Seal(stamp);
        }

        bool SaveAttempt(const Lifecycle::Stamp& stamp)
        {
            if (!Lifecycle::Valid(stamp))
                return false;
            // Under the held client lock, replace the record atomically. It
            // must be published before attempting to start a new resident host.
            const int fd = open(AttemptTemp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd < 0)
                return false;
            const auto* bytes = reinterpret_cast<const char*>(&stamp);
            std::size_t sent = 0;
            bool ok = fchmod(fd, 0600) == 0;
            while (ok && sent < sizeof stamp)
            {
                const auto n = write(fd, bytes + sent, sizeof stamp - sent);
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0)
                {
                    ok = false;
                    break;
                }
                sent += static_cast<std::size_t>(n);
            }
            if (close(fd))
                ok = false;
            if (ok && std::rename(AttemptTemp, Attempt) == 0)
                return true;
            (void)unlink(AttemptTemp);
            return false;
        }

        bool ClearStaleRuntime()
        {
            // Only called after a new boot has been established. Never remove
            // the live client.lock inode, assets, logs, or unrelated files.
            // Retain the old attempt stamp until every other cleanup succeeds.
            const char* paths[] = {Marker,
                                   RequestPath,
                                   RequestTemp,
                                   ResponsePath,
                                   InputPath,
                                   PBZ_RUNTIME_DIR "/response.tmp",
                                   PBZ_RUNTIME_DIR "/input.tmp",
                                   PBZ_RUNTIME_DIR "/preflight.tmp",
                                   PBZ_RUNTIME_DIR "/preflight.bin",
                                   PBZ_RUNTIME_DIR "/hook_ack.bin",
                                   PBZ_RUNTIME_DIR "/hook_ack.tmp",
                                   PBZ_RUNTIME_DIR "/hook_request.bin",
                                   PBZ_RUNTIME_DIR "/hook_request.tmp",
                                   PBZ_RUNTIME_DIR "/installed-hook.bin",
                                   PBZ_RUNTIME_DIR "/unload-menu.bin",
                                   PBZ_RUNTIME_DIR "/unload-request.bin",
                                   PBZ_RUNTIME_DIR "/unload-ui.bin",
                                   PBZ_STOP_FILE,
                                   AttemptTemp,
                                   Attempt};
            for (const auto* path : paths)
                if (unlink(path) && errno != ENOENT)
                {
                    std::printf("Overlay runtime cleanup failed: %s errno=%d\n", path, errno);
                    return false;
                }
            return true;
        }

        // Match the response to this client session and request sequence.
        bool Exchange(Wire::Request& r)
        {
            r.header.session = session;
            r.header.sequence = ++sequence;
            if (!Wire::Valid(r))
                return Result(Error::ProtocolError);
            if (!Publish(r))
                return Result(Error::TransportFailed);
            // Bounded wait. A late response cannot acknowledge a different request.
            const auto start = Now();
            for (unsigned attempt = 0; attempt < 200; ++attempt)
            {
                Wire::Response response{};
                if (ReadRecord(ResponsePath, response) && Wire::Matches(response, r.header))
                {
                    visible = response.visible != 0;
                    return Result(static_cast<Error>(response.error));
                }
                const auto now = Now();
                if (start && now && now - start >= 2000)
                    break;
                usleep(10000);
            }
            visible = false;
            return Result(Error::TransportFailed);
        }

        bool Command(Wire::Op op)
        {
            control.header = {};
            control.header.op = op;
            return Exchange(control);
        }

        bool Hello()
        {
            for (unsigned i = 0; i < 3; ++i)
            {
                if (Command(Wire::Op::Hello))
                    return true;
                if (lastError != Error::CleanupPending)
                    break;
                usleep(100000); // resident callback retries failed widget removal
            }
            return false;
        }

        void CleanupAtExit()
        {
            // Normal return/exit without an explicit Shutdown still cleans
            // widgets, input ownership and the consumer lock. Preserve the
            // existing retry obligation if controller restoration is pending.
            for (unsigned i = 0; connected && (i < 3 || lastError == Error::FocusCleanupPending); ++i)
            {
                if (Shutdown())
                {
                    std::puts("Overlay: automatic unload cleanup complete; resident host retained.");
                    return;
                }
                usleep(100000);
            }
            if (connected)
                std::puts("Overlay exit cleanup not acknowledged; next Hello will retry widget cleanup.");
        }

        // The payload SDK runs .fini destructors on return from main before
        // closing runtime libraries; atexit alone is too late for that path.
        // Both callbacks are harmless after an explicit, successful Shutdown.
        __attribute__((destructor)) void CleanupAtUnload()
        {
            CleanupAtExit();
        }

        bool Control(Wire::Op op)
        {
            if (!connected)
                return Result(Error::NotInitialized);
            if (frame.IsOpen())
                return Result(Error::FrameAlreadyOpen);
            return Command(op);
        }

        // Keep the closer/toggle buttons in the menu until released when
        // possible. Never hold focus indefinitely for a disconnected pad.
        void DrainMenuButtons()
        {
            if (!Focus::Active())
                return;
            constexpr std::uint32_t menuMask =
                Button::Left | Button::Options | Button::Up | Button::Down | Button::Cross | Button::Circle;
            const auto start = Now();
            for (unsigned i = 0; i < 50; ++i)
            {
                Wire::PadSnapshot s{};
                const auto now = Now();
                if (!ReadRecord(InputPath, s) || s.magic != Wire::Magic || s.version != Wire::Version ||
                    s.session != session || !s.connected || !now || now < s.sampledAt || now - s.sampledAt > 1000 ||
                    !(s.buttons & menuMask) || now - start >= 1000)
                    break;
                if (!Focus::Renew())
                    break;
                usleep(20000);
            }
        }

        bool ReleaseFocus(bool drain = false)
        {
            captureOpening = false;
            if (!captureEnabled)
                return true;
            if (drain)
                DrainMenuButtons();
            return Focus::Release();
        }

        bool CaptureAfterRender(bool success)
        {
            if (!captureEnabled)
                return success;
            const auto error = lastError;
            if (success && visible && (captureOpening ? Focus::Renew() : Focus::Acquire()))
            {
                captureOpening = true;
                return Result(Error::None);
            }
            // A failed focus acquisition must never leave an interactive
            // overlay drawn with the controller still routed to the game.
            const bool restored = ReleaseFocus();
            (void)Command(Wire::Op::Hide);
            return Result(!restored ? Error::FocusCleanupPending : success ? Error::FocusUnavailable : error);
        }
    }

    bool Initialize()
    {
        if (connected)
            return Result(Error::None);
        // Match the sole hardware-validated test firmware; do not guess on others.
        if ((common_fps::ps5::stable_sampler::firmware_sdk_version() & 0xffff0000u) != 0x13600000u)
            return Result(Error::UnsupportedFirmware);
        // An older payload's host uses a different mailbox. Never stack
        // a relocated host while its legacy attempt state still exists.
        if (Exists(PBZ_LEGACY_RUNTIME_DIR "/attempt.lock") || Exists(PBZ_LEGACY_RUNTIME_DIR "/renderer.pid"))
        {
            std::puts("Legacy overlay state exists. Reboot, then archive the old NightFyreOverlay-v1 directory before "
                      "loading this build.");
            return Result(Error::HostUnavailable);
        }
        if (!pbz_prepare_data_folders())
            return Result(Error::HostUnavailable);
        lockFd = open(ClientLock, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (lockFd < 0)
            return Result(Error::TransportFailed);
        if (flock(lockFd, LOCK_EX | LOCK_NB))
        {
            ReleaseClient();
            return Result(Error::ClientBusy);
        }
        session = NewSession();
        sequence = 0;
        if (!session)
        {
            ReleaseClient();
            return Result(Error::TransportFailed);
        }
        if (!exitHook)
        {
            if (std::atexit(CleanupAtExit) != 0)
            {
                ReleaseClient();
                return Result(Error::RuntimeUnavailable);
            }
            exitHook = true;
        }

        // Always offer a previous host a fresh Hello first. It removes any
        // abandoned widgets and closes the previous logical session.
        if (Exists(Attempt) || Exists(Marker))
        {
            if (Hello())
            {
                connected = true;
                if (!SaveAttempt(CurrentStamp()))
                    std::puts("Overlay: live host reused; could not update lifetime record.");
                else
                    std::puts("Overlay: previous session cleaned; resident host reused.");
                return Result(Error::None);
            }
            const auto error = lastError;
            if (error != Error::TransportFailed)
            {
                ReleaseClient();
                return Result(error);
            }
            Lifecycle::Stamp saved{};
            if (!ReadRecord(Attempt, saved) || !Lifecycle::NewBoot(saved, CurrentStamp()))
            {
                std::puts("Overlay: prior host did not answer; no verified new boot. Not starting a second host.");
                ReleaseClient();
                return Result(Error::HostUnavailable);
            }
            std::puts("Overlay: new boot detected; clearing stale runtime state.");
            if (!ClearStaleRuntime())
            {
                ReleaseClient();
                return Result(Error::HostUnavailable);
            }
        }
        if (!SaveAttempt(CurrentStamp()))
        {
            ReleaseClient();
            return Result(Error::HostUnavailable);
        }
        // Publish a harmless empty placeholder before the worker starts reading.
        control.header = {}; // session and sequence stay zero, so it is ignored.
        if (!pbz_runtime_preflight() || !Publish(control) || !common_fps::ps5::ensure_shellui_renderer())
        {
            ReleaseClient();
            return Result(Error::HostUnavailable);
        }
        if (!Hello())
        {
            const auto e = lastError;
            ReleaseClient();
            return Result(e == Error::TransportFailed ? Error::HostUnavailable : e);
        }
        connected = true;
        if (!SaveAttempt(CurrentStamp()))
            std::puts("Overlay: host online; could not refresh lifetime record.");
        return Result(Error::None);
    }

    // Controller input and focus ownership.
    bool SetInputCapture(bool enabled)
    {
        if (!connected)
            return Result(Error::NotInitialized);
        if (frame.IsOpen())
            return Result(Error::FrameAlreadyOpen);
        if (enabled == captureEnabled)
            return Result(Error::None);
        if (!enabled)
        {
            if (visible)
                return Result(Error::InvalidArgument);
            if (!ReleaseFocus(true) || !Focus::Stop())
                return Result(Error::FocusCleanupPending);
            captureEnabled = false;
            return Result(Error::None);
        }
        if (visible)
            return Result(Error::InvalidArgument); // opt in before drawing
        if (!Focus::Start())
            return Result(Error::FocusUnavailable);
        captureEnabled = true;
        return Result(Error::None);
    }

    bool HasInputCapture()
    {
        return captureEnabled && Focus::Active();
    }

    bool PollInput(InputState& input)
    {
        input = {};
        if (!connected)
            return Result(Error::NotInitialized);
        const auto now = Now();
        if (!inputEnabled || now >= inputRefreshAt)
        {
            if (!Control(Wire::Op::EnableInput))
            {
                inputTracker.Reset();
                if (captureEnabled && (captureOpening || Focus::Active()))
                    (void)Hide();
                return false;
            }
            inputEnabled = true;
            inputRefreshAt = Now() + 2000;
        }
        Wire::PadSnapshot sample{};
        if (!ReadRecord(InputPath, sample) || !inputTracker.Consume(sample, session, Now(), input))
        {
            inputTracker.Reset();
            if (captureEnabled && (captureOpening || visible || Focus::Active()))
                (void)Hide();
            return Result(Error::TransportFailed);
        }
        // Give system buttons priority and suppress simultaneous menu actions. Reuse
        // the normal hide/conditional focus-release path; no system IPC polling.
        if (captureEnabled && captureOpening && input.WasPressed(Button::PS | Button::Share))
        {
            const auto dismissed = input.WasPressed(Button::PS) ? Error::DismissedByPS : Error::DismissedByShare;
            input = {};
            const bool hidden = Hide();
            return Result(hidden ? dismissed : lastError);
        }
        if (captureEnabled && captureOpening && (!visible || !input.connected || !Focus::Renew()))
        {
            input = {};
            const bool hidden = Hide();
            return Result(hidden ? Error::FocusUnavailable : lastError);
        }
        return Result(Error::None);
    }

    // Assemble commands locally; EndFrame submits the completed frame.
    bool BeginFrame()
    {
        return connected ? Result(frame.Begin()) : Result(Error::NotInitialized);
    }

    bool DrawRect(const char* id, float x, float y, float w, float h, Color c)
    {
        return connected ? Result(frame.Rect(id, x, y, w, h, c)) : Result(Error::NotInitialized);
    }

    bool DrawText(const char* id, float x, float y, const char* value, int size, Color c)
    {
        return connected ? Result(frame.Text(id, x, y, value, size, c)) : Result(Error::NotInitialized);
    }

    bool EndFrame()
    {
        if (!connected)
            return Result(Error::NotInitialized);
        const auto e = frame.Finish();
        if (e != Error::None)
            return Result(e);
        if (!frame.request.header.count)
        {
            const bool removed = Exchange(frame.request);
            const auto error = lastError;
            const bool restored = ReleaseFocus(true);
            return Result(!restored ? Error::FocusCleanupPending : removed ? Error::None : error);
        }
        return CaptureAfterRender(Exchange(frame.request));
    }

    void CancelFrame()
    {
        frame.Cancel();
        Result(Error::None);
    }

    // Visibility and cleanup; the resident host remains available.
    bool Show()
    {
        if (!connected || frame.IsOpen())
            return Control(Wire::Op::Show);
        return CaptureAfterRender(Control(Wire::Op::Show));
    }

    bool Hide()
    {
        if (!connected || frame.IsOpen())
            return Control(Wire::Op::Hide);
        const bool removed = Control(Wire::Op::Hide);
        const auto error = lastError;
        const bool restored = ReleaseFocus(true);
        return Result(!restored ? Error::FocusCleanupPending : removed ? Error::None : error);
    }

    bool IsVisible()
    {
        return Control(Wire::Op::Status) && visible;
    }

    bool Shutdown()
    {
        if (!connected)
            return Result(Error::None);
        frame.Cancel();
        // Hide first, then return controller ownership and confirm cleanup.
        if (captureEnabled)
        {
            (void)Command(Wire::Op::Hide);
            if (!ReleaseFocus(true) || !Focus::Stop())
                return Result(Error::FocusCleanupPending);
            captureEnabled = false;
        }
        if (!Command(Wire::Op::Close))
            return false; // Retain client ownership on failure.
        // The host is intentionally resident; only the consumer is closed.
        // Refresh the monotonic high-water mark for the next boot check.
        if (!SaveAttempt(CurrentStamp()))
            std::puts("Overlay: session closed; could not refresh lifetime record.");
        ReleaseClient();
        return Result(Error::None);
    }

    Error GetLastError()
    {
        return lastError;
    }

    const char* GetErrorString(Error error)
    {
        switch (error)
        {
            case Error::None:
                return "No error";
            case Error::FrameAlreadyOpen:
                return "A frame is already open";
            case Error::FrameNotOpen:
                return "No frame is open";
            case Error::InvalidArgument:
                return "Invalid drawing argument";
            case Error::DuplicateId:
                return "Duplicate widget ID";
            case Error::CapacityExceeded:
                return "Draw command limit reached";
            case Error::RuntimeUnavailable:
                return "Mono/PUI runtime unavailable";
            case Error::SceneUnavailable:
                return "ShellUI Game scene unavailable";
            case Error::NativeCallFailed:
                return "PUI widget call failed";
            case Error::CleanupPending:
                return "Widget cleanup must be retried";
            case Error::NotInitialized:
                return "Overlay client is not initialized";
            case Error::UnsupportedFirmware:
                return "Firmware is outside the supported test family";
            case Error::HostUnavailable:
                return "Resident host could not be confirmed";
            case Error::ClientBusy:
                return "Another overlay client owns the session";
            case Error::TransportFailed:
                return "Local command transport failed or timed out";
            case Error::ProtocolError:
                return "Incompatible or malformed overlay message";
            case Error::FocusUnavailable:
                return "Controller focus could not be verified";
            case Error::FocusCleanupPending:
                return "Controller focus restoration pending";
            case Error::DismissedByPS:
                return "Menu dismissed by PS button";
            case Error::DismissedByShare:
                return "Menu dismissed by Create/Share button";
        }
        return "Unknown error";
    }
}
