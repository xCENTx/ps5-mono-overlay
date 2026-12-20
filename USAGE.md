# Consumer API

Include `ps5-overlay.hpp` and link the default `libps5-overlay.a`.

| Function | Contract |
| --- | --- |
| Initialize() | Acquire the exclusive local client lock, reuse a compatible live host or start the host once on firmware 13.60. A new client cleans up abandoned widgets first. |
| PollInput(input) | Opt in to digital controller snapshots; poll on the consumer thread, preferably before starting a frame. |
| SetInputCapture(enabled) | Opt in/out while hidden; native game controller-focus lease is acquired on successful display and released on hide/close. |
| HasInputCapture() | Reports the guardian's most recent verified held state. |
| BeginFrame() | Start a fresh command list. |
| DrawRect(id, x, y, w, h, color) | Submit a rectangle. |
| DrawText(id, x, y, text, size, color) | Submit a native text label. |
| EndFrame() | Transfer the complete frame and wait for the UI-thread response. An empty frame hides the widgets. |
| CancelFrame() | Discard only the pending frame, not the last visible frame. |
| Hide() | Remove owned widgets; preserve the last non-empty frame. |
| Show() | Re-display the last non-empty frame for the current client. |
| IsVisible() | Query whether the host last attached its widgets successfully. This is not a guarantee that another system scene does not cover them. |
| Shutdown() | Remove owned widgets and release the client lock after acknowledgement. The reusable host stays resident. |
| GetLastError() / GetErrorString(error) | Check an operation's result. |

Use a single calling thread per client, and only one active client process
at a time. A failed Shutdown retains ownership so the caller can retry.
Closing the process releases the OS client lock, but does not guarantee
widget cleanup; a subsequent Initialize performs cleanup before starting.
There is no full resident-image unload yet.

Rectangles and labels have unique stable IDs per frame. The limits are 128
commands, 47-byte IDs, 255-byte UTF-8 text and font sizes 1–128. Duplicate IDs,
non-finite coordinates, invalid dimensions, or exceeding capacity reject the
entire pending frame. This is a retained PUI abstraction, not a high-frequency
GPU drawing API; only rectangles and text are supported.

## Transport and errors

The default client uses a dedicated local file mailbox. The resident worker
reads complete fixed-size versioned requests (no pointers) and publishes
responses atomically; only the existing UI thread calls PUI. Requests and
responses include a session and sequence. A response must match the current
request. The host validates lengths, counts, command kinds, terminated
strings, geometry and session/sequence. A local rendering operation has a
bounded wait (about two seconds, excluding startup). The initial host
startup has its own longer bounded wait. No network listener is created.

A missing scene or native error can produce a failed EndFrame/Show result.
The desired frame remains queued for retry while the scene changes; Hide or
Shutdown cancels that desired display. A transport timeout is not proof
that a command did not execute; for critical cleanup, retry Shutdown and
wait for acknowledgement. IsVisible reports the last attachment state,
not pixels observed by a person.

The file mailbox is for cooperative **trusted local homebrew**, not a security
boundary against another privileged process. It inherits the reference host's
shared directory permissions and is not an authenticated remote interface.
Never expose its files over an untrusted network.

## Controller input (v0.3.0 development)

`PollInput(InputState&)` enables the reader on the resident worker thread,
not the UI thread. Poll at about 60 Hz. The snapshot contains digital
`buttons`, `pressed`, `released` and `connected`. A false return means
no valid, fresh snapshot is available; a true return with `connected=false`
means no usable controller. Initial attachment and reconnection establish
a baseline without synthetic press events. The helper
`input.ChordPressed(Button::Left | Button::Options)` fires on a chord edge,
not every frame while held. The snapshot transport is latest-state only
(not a queued event stream); short taps may be missed by slow consumers.

```cpp
NF::Overlay::InputState input;
if (NF::Overlay::PollInput(input) && input.connected) {
    using namespace NF::Overlay;
    if (input.ChordPressed(Button::Left | Button::Options)) {
        // Toggle an application-owned menu visibility flag.
    }
}
```

The client renews a bounded input-reading lease while polling; the worker
stops reading and closes only its own acquired handle when the session
closes or polling ceases. Borrowed ShellUI handles are never closed.
Snapshots are published on changes and a heartbeat, scoped to a session,
and rejected when stale. Read errors/disconnects trigger a bounded retry.

**Native controller focus (13.60, experimental):** initialize, call
`SetInputCapture(true)` while hidden, then use the normal drawing, visibility,
and input APIs. Successful `EndFrame()` or `Show()` acquires controller
ownership for the visible menu. The native setter from Kabuki transfers
focus to ShellUI; the guarded read-only observation of the application
and controller owners checks the exact 13.60 fingerprints and verifies
read-back before accepting the lease. Focus acquisition fails closed
if the controller is already owned by ShellUI, either owner is invalid,
or the firmware/profile cannot be verified. Application and controller
ownership are stored separately, as in Kabuki.

The guardian serializes the native calls, observes owner changes and
releases on a 3.5-second polling timeout or application/focus change.
Normal hide/close waits briefly for menu buttons to be released before
restoring the original owner; failed restoration is retried. Normal
exit attempts restoration too. The guardian is a thread of the consumer
process, not an independent crash supervisor: SIGKILL, a full process
crash, or a system failure can prevent recovery. Reboot if normal focus
cannot return. The previous owner is never blindly restored over a
system dialog or a new application. `Shutdown()` must succeed before
the payload exits; the demo retries pending focus restoration.

This controls native focus to the running game, not every ShellUI/system
key event. The opening chord can still reach a game before focus transfer;
the close-button release drain is bounded. Kabuki also has a separate
ShellUI key-event gate which is not included. Focus diagnostics are in the overlay's `logs/focus.log`. The native game focus path was hardware-tested successfully on firmware
13.60. The new PS/system-overlay dismissal still needs verification in
the external payload context.

### System overlay priority

With native capture enabled, the guardian polls the read-only system
status and observes the system UI overlaid flag (not the separate
background-execution flag). On an active system overlay,
`PollInput()` dismisses the menu and returns `Error::SystemUiActive`;
the demo stays alive and does not reopen automatically. If the pad
provider exposes the raw PS press edge, that also requests dismissal.
The PS button is never blocked. The guardian will not set controller
focus back to a game while the system UI flag is active; it waits for
a clear status or observes an external owner change. A failed status
query after an active system overlay does not imply that it has closed.

Retail PS5 commonly intercepts the PS button before ordinary pad reads,
and the native system-status flag is not yet verified from this payload
context. If unavailable, the existing ownership-loss fallback continues
to work; direct PS dismissal is best-effort until hardware-confirmed.
Inspect `logs/focus.log` for `SYSTEM_UI status` diagnostics.

`InputState::Consume(mask)` remains a cooperative helper that removes
specified bits from an application-owned input copy without changing
native focus.

After a full reboot, archive the previous overlay's dedicated directory
before deploying v0.3.0. The new wire version refuses to reuse v0.2.0
hosts rather than stacking another renderer. The shared frameworks parent
and other libraries should be left untouched.

## Data directory and migration

`Initialize()` creates the shared `/data/NightFyre Frameworks/` directory
if absent, then prepares `ps5-mono-overlay/` and its `assets/`, `logs/`
and `runtime/` subdirectories. The shared parent is not chmod'ed if it
already exists; the overlay keeps the reference host's shared permissions
inside its own directory only. All paths are derived from
`host/reference/pbz-paths.h`.

**Upgrading from the original v0.2.0 test build:** fully reboot the console
first. After reboot, archive or rename the old
`/data/NightFyreOverlay-v1/` directory. The relocated client refuses to
start if legacy attempt or renderer markers remain at the old path,
because the previous host might still be resident. Do not move or remove
that directory while the old host may be live. Do not deploy the old ELF
again after starting the relocated host (the old binary cannot know
about the new directory).

## Restart and recovery

- First Initialize creates an attempt marker in a dedicated runtime folder.
- Later clients must receive a fresh Hello response. The library does not
  blindly load another image if it cannot establish that the existing host
  is live. A crashed host or a stale marker fails closed.
- The original one-attempt marker is intentionally retained even when
  Shutdown succeeds. If there is no live host after a full console reboot,
  archive the logs and remove only the dedicated
  `/data/NightFyre Frameworks/ps5-mono-overlay/` directory after reboot, then retry. Never
  delete the lock while the previous session may still be active.
- No ShellUI event gate, autoload, system-file persistence or automatic
  reboot is included. No line/circle methods yet.

This conservative recovery boundary is deliberate until the consolidated
build is verified on the real console.
