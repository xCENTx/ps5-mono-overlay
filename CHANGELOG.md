# Changelog

## v0.3.0 — Controller Input & Lifecycle

**NightFyre Frameworks · Hardware-validated on PS5 firmware 13.60 (`0x13600007`)**

This milestone extends the self-contained native Mono/PUI overlay library with controller-driven menus and a reusable, boot-aware host lifecycle. Consumers do not need to load a separate host payload.

### What's new

- Digital controller snapshots, press/release edges and chord detection through `PollInput(InputState&)`.
- Opt-in native controller focus in game scenes with guarded acquisition and restoration.
- Menu toggle, navigation, selection, and Close/exit actions in the controller demo.
- PS and Create/Share dismiss the NightFyre menu without blocking the system buttons.
- Automatic cleanup on normal consumer return/exit; explicit `Shutdown()` remains recommended.
- Reuse the resident host on repeat deployments; clean abandoned UI before a new session.
- Recover stale runtime files following a verified console reboot without removing assets or logs.
- Added controller and lifecycle smoke-test payload targets.

### Controller demo

| Input | Action |
| --- | --- |
| D-pad Left + Options | Toggle menu |
| Up / Down | Navigate |
| Cross | Select |
| Circle | Hide |
| PS / Create | Hide and yield to the system UI |
| Close menu item | Exit consumer; retain reusable host |

### Build

Requires Linux and the public [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk).

```sh
export PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk
make
make controller-demo
make lifecycle-demo
make host-test
```

The default build produces `lib/libps5-overlay.a`. The controller demo produces `bin/NightFyreControllerDemo.elf`; the lifecycle demo produces `bin/NightFyreLifecycleDemo.elf`. See [README.md](README.md) and [USAGE.md](USAGE.md) for integration instructions.

### Compatibility & migration

- Tested on firmware **13.60 only**; other firmware profiles are not supported.
- Upgrading from v0.2.0: fully reboot, then archive the previous overlay's dedicated directory as described in USAGE.md. Do not run incompatible host versions simultaneously.
- A live compatible v0.3 development host can be reused. If an old zero-byte attempt marker remains following a full reboot, archive only its runtime folder once.
- The host is intentionally retained; full resident-image unloading is not included. Forced termination may bypass cleanup; uncertain same-boot state fails closed. Use a safe/paused game scene.

### Validation

- Desktop C++20 mock regression suite passed.
- Maintainer hardware-verified menu drawing, controller focus and restoration, PS/Create dismissal, repeated deployment, normal-return cleanup and restart recovery on 13.60.

### Credits

Thanks to Phantom Blade Zero/Common FPS for the reference rendering host, Kabuki and kalkleven's 13.60 port for controller-focus research, and Octet for the Create button mapping. See [CREDITS.md](CREDITS.md) and [LICENSE](LICENSE) for attribution and licensing (GPL-3.0-or-later).

**Full changes:** [PR #2](https://github.com/xCENTx/ps5-mono-overlay/pull/2).
