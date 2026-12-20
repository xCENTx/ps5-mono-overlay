# ps5-mono-overlay

A self-contained C++20 native PlayStation 5 overlay library for ordinary
homebrew payloads. It manages its resident ShellUI host, Mono/PUI rendering
backend, local drawing command transport and widget lifecycle internally.

**Version 0.3.0 (controller-input development branch).**
Read-only controller input has been hardware-validated on 13.60 by the
maintainer; native focus capture is experimental and awaits console testing.
The prior v0.2.0 was hardware-validated on firmware 13.60.
The consolidated library passed three consecutive deployments without rebooting,
with visible rendering, hide/show and widget cleanup on each. The subsequent
relocation to the shared NightFyre Frameworks data directory also passed the
maintainer's console validation on 13.60 (0x13600007). Other firmware versions
and full resident-image unloading are not validated or supported.

## Quick start

```cpp
#include "ps5-overlay.hpp"

// This runs in your ordinary payload, not inside ShellUI.
bool DrawMenu()
{
    using namespace NF::Overlay;
    if (!Initialize()) return false;
    if (!BeginFrame()) return false;

    DrawRect("panel", 80, 90, 360, 150, {17, 23, 31, 230});
    DrawText("title", 92, 100, "NightFyre Overlay", 24);
    DrawText("item", 92, 144, "Demo option", 20);
    return EndFrame();
}
```

When finished, call `Hide()` to remove the widgets while retaining the frame
for `Show()`, or `Shutdown()` to clean up and release this client's session.
The host remains resident for future clients. A subsequent payload calls
`Initialize()` normally; no separate host deployment is needed.

## Build and integrate

On Linux with the public [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk):

```sh
export PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk
make
make demo
```

`make` creates `lib/libps5-overlay.a` including the embedded resident host.
`make demo` creates `bin/NightFyreOverlayDemo.elf`, an ordinary payload
consumer that displays, hides, re-displays and cleans up a test menu.
Deploy only the demo ELF with your existing loader. Do not load the
intermediate resident image separately.

To use in another project, add this repository as a dependency, build it
as above, include `include/`, compile your own C++20 payload, and link the
archive followed by the system libraries:

```sh
"$PS5_PAYLOAD_SDK/bin/prospero-clang++" -std=c++20 \
  -I/path/to/ps5-mono-overlay/include main.cpp \
  /path/to/ps5-mono-overlay/lib/libps5-overlay.a \
  -lkernel_sys -lSceLibcInternal -lSceSystemService -lSceNotification -lSceNet \
  -o my-payload.elf
```

The same link flags are provided in `ps5-mono-overlay.mk`. No proprietary
SDK, game-specific code, game-memory access API, controller interception or
external debug service is required by the consumer.

## Controller demo (development)

```sh
make controller-demo
```

Deploy `bin/NightFyreControllerDemo.elf` **only in a safe/paused scene**.
The consumer reads opt-in digital button snapshots with `PollInput(InputState&)`.
Use D-pad Left + Options to toggle the menu, Up/Down to navigate, Cross to
select, and Circle, PS or Create/Share to hide. Close removes the widgets and exits the demo,
leaving the reusable host resident. The original timed rendering demo
remains available as `make demo`.

### Native controller focus (experimental)

The controller demo opts in with `SetInputCapture(true)`. When its menu
is visible in a game scene, the library attempts Kabuki's native
controller-focus transfer to ShellUI, checks the observed owner, and
restores the previous owner on hide/close. The guardian runs in the
consumer process and expires its lease if polling stalls. On failed
acquisition or loss of focus, the demo hides rather than proceeding with
unowned navigation. No game executable or ShellCore code is patched.

The PS button was observed in the 13.60 raw input diagnostic as `0x00010000`;
PS dismissal was subsequently verified on console. In capture mode `PollInput`
hides on PS or Create/Share (`0x00000001`, see [Octet pad mapping](https://github.com/sub0x00001/octet/blob/main/src/pad.h))
press edges, using the existing hide and guarded restoration path rather than
querying system UI status. Neither system button is intercepted. Create/Share
dismissal was also confirmed on the console.

This is the focus-transfer part of Kabuki, **not its ShellUI key-event gate**.
It is restricted to the exact 13.60 fingerprint profile. Home/system dialogs
are not supported by exclusive mode; the opening chord can reach the game
before transfer, and system UI input is not explicitly suppressed.
The focus path was validated on 13.60. Use a safe game scene
and verify controller return on hide and close; do not force-kill the
consumer while it holds focus. Recovery from whole-process termination
may require reboot. Drawing and ordinary read-only input remain available
without opting in.

Credits: [Kabuki](https://github.com/stupiditytries/kabuki-ps5) and
[kalkleven's 13.60 port](https://github.com/kalkleven/kabuki-ps5-13.60/blob/main/src/daemon/capture-parent.inc),
GPL-3.0-or-later.

The wire version changed from v0.2.0. Before testing for the first time, fully reboot and archive only
`/data/NightFyre Frameworks/ps5-mono-overlay/` from v0.2.0. Do not deploy
the older v0.2.0 ELF alongside this one. The focus extension does not
change the v0.3.0 wire protocol.

## Architecture

```text
Your payload
    NF::Overlay::Initialize / BeginFrame / DrawRect / DrawText / EndFrame
            |
            | local, bounded drawing messages + matching responses
            v
Library-managed resident host
            |
            | existing UI-thread callback
            v
Native PUI drawing backend
```

The launcher/loader is a private implementation detail of the library, based
on the supplied Phantom Blade Zero/Common FPS host used for the validated
first-menu test. The native backend remains retained mode: stable IDs preserve
widgets and unchanged properties are not re-applied. No new network ports
are opened by this library.

The library automatically prepares its own data directory on first
`Initialize()`:

```text
/data/NightFyre Frameworks/
    ps5-mono-overlay/
        assets/
        logs/
        runtime/
```

See [USAGE.md](USAGE.md) for the exact API contract, migration and recovery behavior.

### Host and consumer lifecycle

The host is intentionally reusable for the life of the console boot.
`Shutdown()` removes widgets, disables input and restores controller focus;
the standalone client also registers normal-return/exit cleanup. A later
client obtains the lock and sends a fresh `Hello` to clean abandoned UI
before reusing the host. `attempt.lock` now records a boot-scoped lifetime
stamp using the SDK's kernel-session value and monotonic uptime. If no
resident host answers and a new boot can be verified, initialization clears
only its known stale runtime files and starts a fresh host. If identity is
uncertain, it refuses to start a duplicate host. Old unversioned markers
can be upgraded by a live Hello or by a one-time runtime archive after reboot.

`make lifecycle-demo` builds `bin/NightFyreLifecycleDemo.elf`, a short
normal-return test that intentionally omits `Shutdown()`. Run in a safe
game scene: its menu should disappear and focus should return automatically.
The reboot recovery and normal-return cleanup still need console testing.

## Validation and first hardware test

```sh
make host-test
```

The desktop tests exercise the original arbitrary-color native backend and
the new client frame builder, wire validation, resident session, visibility,
reconnection, stale requests, and native cleanup failures. They are mocks,
not hardware or a PS5 emulator.

For the relocated build, reboot the 13.60 console and archive the old
`/data/NightFyreOverlay-v1/` directory (see USAGE.md), then enable your usual
homebrew environment. Do not start the older menu test or other custom
overlays. Open a local game and manually load the standalone demo. Check
that it shows for five seconds, hides, shows again and cleans up. Then
deploy the **same ELF a second time without rebooting**: it should reuse
the host via a fresh handshake. The logs under
`/data/NightFyre Frameworks/ps5-mono-overlay/logs/` distinguish host startup from client
operations. This build modifies a live system UI runtime and is experimental;
stop if there is a freeze/restart. Do not configure autoload.

## Advanced native-only backend

Existing developers who already manage a compatible Mono-attached UI thread
can still compile `src/ps5-overlay.cpp` or use `make native` and link
`lib/libps5-overlay-native.a`. The original
`PS5_OVERLAY_IMPLEMENTATION` single-header macro is also retained for this
mode. Only the existing native drawing/frame/cleanup entry points are
implemented in this advanced build; the new standalone client lifecycle
functions require the default archive.

## Credits

See [CREDITS.md](CREDITS.md), [LICENSE](LICENSE), and
[host/reference/](host/reference/) for the vendor notices and licenses.
GPL-3.0-or-later. No original Phantom game artwork or gameplay code is
included in this library.

NightFyre Frameworks — independent educational and homebrew development.
