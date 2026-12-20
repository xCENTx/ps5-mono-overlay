// Standalone consumer API. All PUI calls execute in the resident host.
#include "ps5-overlay.hpp"
#include "ClientFrame.hpp"
#include "InputTracker.hpp"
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

namespace NF::Overlay
{
    namespace
    {
        constexpr const char* RequestPath = PBZ_RUNTIME_DIR "/request.bin";
        constexpr const char* RequestTemp = PBZ_RUNTIME_DIR "/request.tmp";
        constexpr const char* InputPath = PBZ_RUNTIME_DIR "/input.bin";
        constexpr const char* ResponsePath = PBZ_RUNTIME_DIR "/response.bin";
        constexpr const char* Attempt = PBZ_RUNTIME_DIR "/attempt.lock";
        constexpr const char* Marker = PBZ_RUNTIME_DIR "/renderer.pid";
        constexpr const char* ClientLock = PBZ_RUNTIME_DIR "/client.lock";
        int lockFd = -1;
        bool connected = false;
        bool visible = false, inputEnabled = false, captureEnabled = false;
        bool captureExitHook = false, captureOpening = false, systemDismissPending = false;
        Client::InputTracker inputTracker;
        std::uint64_t session = 0, sequence = 0, inputRefreshAt=0;
        Client::Frame frame;
        Wire::Request control;
        Error lastError = Error::None;

        bool Result(Error e) { lastError = e; return e == Error::None; }
        std::uint64_t Now()
        {
            timespec t{};
            if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return 0;
            return std::uint64_t(t.tv_sec)*1000 + std::uint64_t(t.tv_nsec)/1000000;
        }
        std::uint64_t NewSession()
        {
            timespec a{}, b{};
            if (clock_gettime(CLOCK_MONOTONIC, &a) || clock_gettime(CLOCK_REALTIME, &b)) return 0;
            const auto x = (std::uint64_t(a.tv_sec)<<32) ^ std::uint64_t(a.tv_nsec) ^
                (std::uint64_t(b.tv_sec)<<16) ^ std::uint64_t(b.tv_nsec) ^ std::uint64_t(getpid());
            return x ? x : 1;
        }
        void ReleaseClient()
        {
            frame.Cancel();
            connected = visible = inputEnabled = captureEnabled = captureOpening = systemDismissPending = false;
            inputTracker.Reset(); inputRefreshAt=0;
            if (lockFd >= 0) { close(lockFd); lockFd = -1; }
        }
        bool Exists(const char* path)
        {
            struct stat info{};
            return lstat(path,&info) == 0 || errno != ENOENT;
        }
        bool Publish(const Wire::Request& r)
        {
            const int fd = open(RequestTemp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0666);
            if (fd < 0) return false;
            // ShellUI accesses this dedicated file through the reference FD bridge.
            if (fchmod(fd,0666)) { close(fd); return false; }
            const auto* data = reinterpret_cast<const char*>(&r);
            std::size_t sent = 0;
            while (sent < sizeof r)
            {
                const auto n = write(fd,data+sent,sizeof r-sent);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) { close(fd); return false; }
                sent += static_cast<std::size_t>(n);
            }
            if (close(fd)) return false;
            return std::rename(RequestTemp,RequestPath) == 0;
        }
        template<class T> bool ReadRecord(const char* path,T& r)
        {
            const int fd = open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
            if (fd < 0) return false;
            FILE* fp = fdopen(fd,"rb");
            if (!fp) { close(fd); return false; }
            bool ok = std::fread(&r,1,sizeof r,fp)==sizeof r && std::fgetc(fp)==EOF && !std::ferror(fp);
            if (std::fclose(fp)) ok = false;
            return ok;
        }
        bool Exchange(Wire::Request& r)
        {
            r.header.session=session; r.header.sequence=++sequence;
            if (!Wire::Valid(r)) return Result(Error::ProtocolError);
            if (!Publish(r)) return Result(Error::TransportFailed);
            // Bounded wait. A late response cannot acknowledge a different request.
            const auto start = Now();
            for (unsigned attempt=0; attempt<200; ++attempt)
            {
                Wire::Response response{};
                if (ReadRecord(ResponsePath,response) && Wire::Matches(response,r.header))
                {
                    visible = response.visible != 0;
                    return Result(static_cast<Error>(response.error));
                }
                const auto now=Now();
                if (start && now && now-start>=2000) break;
                usleep(10000);
            }
            visible=false;
            return Result(Error::TransportFailed);
        }
        bool Command(Wire::Op op)
        {
            control.header = {}; control.header.op = op;
            return Exchange(control);
        }
        bool Control(Wire::Op op)
        {
            if (!connected) return Result(Error::NotInitialized);
            if (frame.IsOpen()) return Result(Error::FrameAlreadyOpen);
            return Command(op);
        }
        // Keep the closer/toggle buttons in the menu until released when
        // possible. Never hold focus indefinitely for a disconnected pad.
        void DrainMenuButtons()
        {
            if (!Focus::Active()) return;
            constexpr std::uint32_t menuMask=Button::Left|Button::Options|Button::Up|
                Button::Down|Button::Cross|Button::Circle;
            const auto start=Now();
            for (unsigned i=0;i<50;++i)
            {
                Wire::PadSnapshot s{};
                const auto now=Now();
                if (!ReadRecord(InputPath,s) || s.magic!=Wire::Magic ||
                    s.version!=Wire::Version || s.session!=session || !s.connected ||
                    !now || now<s.sampledAt || now-s.sampledAt>1000 ||
                    !(s.buttons&menuMask) || now-start>=1000)
                    break;
                if (!Focus::Renew()) break;
                usleep(20000);
            }
        }
        bool ReleaseFocus(bool drain=false)
        {
            captureOpening=false;
            if (!captureEnabled) return true;
            if (drain) DrainMenuButtons();
            return Focus::Release();
        }
        bool DismissForSystemUi(bool force=false)
        {
            // Hide before returning input to the system. Do not wait on a
            // focus restore while Control Center still intentionally owns it.
            if (force || visible || captureOpening || systemDismissPending)
            {
                frame.Cancel();
                const bool removed=Command(Wire::Op::Hide);
                const auto error=lastError;
                captureOpening=false;
                if (captureEnabled) Focus::Cancel();
                systemDismissPending=!removed;
                if (!removed) return Result(error);
            }
            return Result(Error::SystemUiActive);
        }
        bool CaptureAfterRender(bool success)
        {
            if (!captureEnabled) return success;
            if (Focus::SystemUiVisible()) return DismissForSystemUi(true);
            const auto error=lastError;
            if (success && visible && (captureOpening ? Focus::Renew() : Focus::Acquire()))
            {
                captureOpening=true;
                return Result(Error::None);
            }
            // A failed focus acquisition must never leave an interactive
            // overlay drawn with the controller still routed to the game.
            const bool restored=ReleaseFocus();
            (void)Command(Wire::Op::Hide);
            return Result(!restored ? Error::FocusCleanupPending :
                          success ? Error::FocusUnavailable : error);
        }
    }

    bool Initialize()
    {
        if (connected) return Result(Error::None);
        // Match the sole hardware-validated test firmware; do not guess on others.
        if ((common_fps::ps5::stable_sampler::firmware_sdk_version() & 0xffff0000u) != 0x13600000u)
            return Result(Error::UnsupportedFirmware);
        // An older payload's host uses a different mailbox. Never stack
        // a relocated host while its legacy attempt state still exists.
        if (Exists(PBZ_LEGACY_RUNTIME_DIR "/attempt.lock") ||
            Exists(PBZ_LEGACY_RUNTIME_DIR "/renderer.pid"))
        {
            std::puts("Legacy overlay state exists. Reboot, then archive the old NightFyreOverlay-v1 directory before loading this build.");
            return Result(Error::HostUnavailable);
        }
        if (!pbz_prepare_data_folders()) return Result(Error::HostUnavailable);
        lockFd = open(ClientLock,O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600);
        if (lockFd < 0) return Result(Error::TransportFailed);
        if (flock(lockFd,LOCK_EX|LOCK_NB))
        {
            ReleaseClient(); return Result(Error::ClientBusy);
        }
        session=NewSession(); sequence=0;
        if (!session) { ReleaseClient(); return Result(Error::TransportFailed); }

        // A prior attempt can only be reused after the live host answers a fresh Hello.
        // Never stack another host if the marker or attempt state is uncertain.
        if (!Exists(Attempt))
        {
            if (Exists(Marker)) { ReleaseClient(); return Result(Error::HostUnavailable); }
            int guard=open(Attempt,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
            if (guard<0) { ReleaseClient(); return Result(Error::HostUnavailable); }
            close(guard);
            // Publish a harmless empty placeholder before the worker starts reading.
            control.header={}; // session and sequence stay zero, so it is ignored.
            if (!pbz_runtime_preflight() || !Publish(control) ||
                !common_fps::ps5::ensure_shellui_renderer())
            {
                ReleaseClient(); return Result(Error::HostUnavailable);
            }
        }
        if (!Command(Wire::Op::Hello))
        {
            const auto e=lastError;
            ReleaseClient();
            return Result(e == Error::TransportFailed ? Error::HostUnavailable : e);
        }
        connected=true;
        return Result(Error::None);
    }
    bool SetInputCapture(bool enabled)
    {
        if (!connected) return Result(Error::NotInitialized);
        if (frame.IsOpen()) return Result(Error::FrameAlreadyOpen);
        if (enabled==captureEnabled) return Result(Error::None);
        if (!enabled)
        {
            if (visible) return Result(Error::InvalidArgument);
            if (!ReleaseFocus(true) || !Focus::Stop())
                return Result(Error::FocusCleanupPending);
            captureEnabled=false; return Result(Error::None);
        }
        if (visible) return Result(Error::InvalidArgument); // opt in before drawing
        if (!Focus::Start()) return Result(Error::FocusUnavailable);
        if (!captureExitHook)
        {
            std::atexit([]{ while (!Focus::Stop()) usleep(100000); });
            captureExitHook=true;
        }
        captureEnabled=true;
        return Result(Error::None);
    }
    bool HasInputCapture() { return captureEnabled && Focus::Active(); }
    bool PollInput(InputState& input)
    {
        input={};
        if (!connected) return Result(Error::NotInitialized);
        if ((captureEnabled && Focus::SystemUiVisible()) || systemDismissPending)
            return DismissForSystemUi();
        const auto now=Now();
        if (!inputEnabled || now>=inputRefreshAt)
        {
            if (!Control(Wire::Op::EnableInput))
            {
                inputTracker.Reset();
                if (captureEnabled && (captureOpening || Focus::Active())) (void)Hide();
                return false;
            }
            inputEnabled=true;
            inputRefreshAt=Now()+2000;
        }
        Wire::PadSnapshot sample{};
        if (!ReadRecord(InputPath,sample) || !inputTracker.Consume(sample,session,Now(),input))
        {
            inputTracker.Reset();
            if (captureEnabled && (captureOpening || visible || Focus::Active())) (void)Hide();
            return Result(Error::TransportFailed);
        }
        // Some pad providers expose PS, but retail system routing may
        // intercept it. The independent system overlay flag covers that case.
        if (visible && input.WasPressed(Button::PS))
        {
            std::puts("SYSTEM_UI PS button observed; dismissing overlay.");
            input={}; return DismissForSystemUi();
        }
        if (captureEnabled && Focus::SystemUiVisible())
        {
            input={}; return DismissForSystemUi();
        }
        if (captureEnabled && captureOpening && (!visible || !input.connected || !Focus::Renew()))
        {
            input={};
            const bool hidden=Hide();
            return Result(hidden ? Error::FocusUnavailable : lastError);
        }
        return Result(Error::None);
    }
    bool BeginFrame()
    {
        if (!connected) return Result(Error::NotInitialized);
        if ((captureEnabled && Focus::SystemUiVisible()) || systemDismissPending)
            return DismissForSystemUi();
        return Result(frame.Begin());
    }
    bool DrawRect(const char* id,float x,float y,float w,float h,Color c)
    { return connected ? Result(frame.Rect(id,x,y,w,h,c)) : Result(Error::NotInitialized); }
    bool DrawText(const char* id,float x,float y,const char* value,int size,Color c)
    { return connected ? Result(frame.Text(id,x,y,value,size,c)) : Result(Error::NotInitialized); }
    bool EndFrame()
    {
        if (!connected) return Result(Error::NotInitialized);
        const auto e=frame.Finish();
        if (e!=Error::None) return Result(e);
        if (!frame.request.header.count)
        {
            const bool removed=Exchange(frame.request);
            const auto error=lastError;
            const bool restored=ReleaseFocus(true);
            return Result(!restored ? Error::FocusCleanupPending : removed ? Error::None : error);
        }
        return CaptureAfterRender(Exchange(frame.request));
    }
    void CancelFrame() { frame.Cancel(); Result(Error::None); }
    bool Show()
    {
        if (!connected || frame.IsOpen()) return Control(Wire::Op::Show);
        if ((captureEnabled && Focus::SystemUiVisible()) || systemDismissPending)
            return DismissForSystemUi();
        return CaptureAfterRender(Control(Wire::Op::Show));
    }
    bool Hide()
    {
        if (!connected || frame.IsOpen()) return Control(Wire::Op::Hide);
        const bool removed=Control(Wire::Op::Hide);
        const auto error=lastError;
        const bool restored=ReleaseFocus(true);
        return Result(!restored ? Error::FocusCleanupPending : removed ? Error::None : error);
    }
    bool IsVisible() { return Control(Wire::Op::Status) && visible; }
    bool Shutdown()
    {
        if (!connected) return Result(Error::None);
        frame.Cancel();
        // Hide first, then return controller ownership and confirm cleanup.
        if (captureEnabled)
        {
            (void)Command(Wire::Op::Hide);
            if (!ReleaseFocus(true) || !Focus::Stop())
                return Result(Error::FocusCleanupPending);
            captureEnabled=false;
        }
        if (!Command(Wire::Op::Close)) return false; // Retain client ownership on failure.
        ReleaseClient(); return Result(Error::None);
    }
    Error GetLastError() { return lastError; }
    const char* GetErrorString(Error error)
    {
        switch (error)
        {
            case Error::None: return "No error";
            case Error::FrameAlreadyOpen: return "A frame is already open";
            case Error::FrameNotOpen: return "No frame is open";
            case Error::InvalidArgument: return "Invalid drawing argument";
            case Error::DuplicateId: return "Duplicate widget ID";
            case Error::CapacityExceeded: return "Draw command limit reached";
            case Error::RuntimeUnavailable: return "Mono/PUI runtime unavailable";
            case Error::SceneUnavailable: return "ShellUI Game scene unavailable";
            case Error::NativeCallFailed: return "PUI widget call failed";
            case Error::CleanupPending: return "Widget cleanup must be retried";
            case Error::NotInitialized: return "Overlay client is not initialized";
            case Error::UnsupportedFirmware: return "Firmware is outside the supported test family";
            case Error::HostUnavailable: return "Resident host could not be confirmed";
            case Error::ClientBusy: return "Another overlay client owns the session";
            case Error::TransportFailed: return "Local command transport failed or timed out";
            case Error::ProtocolError: return "Incompatible or malformed overlay message";
            case Error::FocusUnavailable: return "Controller focus could not be verified";
            case Error::FocusCleanupPending: return "Controller focus restoration pending";
            case Error::SystemUiActive: return "System UI active; overlay dismissed";
        }
        return "Unknown error";
    }
}
