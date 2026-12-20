# Credits

- **NightFyre Frameworks** â€” reusable public interface, generic drawing model, original solid-color PNG encoder, demo, build packaging and host tests.
- **Ghozt910** â€” Phantom Blade Zero menu project, reference implementation and branding (no artwork copied).
- **porhe911** â€” Common FPS for PS5, native PUI renderer foundation.
- **khalifa007 (SimpleFPS)**, **erickdavestech**, and original contributors â€” reference modifications and research.
- **John TÃ¶rnblom** and ps5-payload-sdk contributors â€” public PS5 development toolchain.

Source reference: the user-supplied `PhantomBladeZero-v1.0.0-source.zip`, specifically `PhantomBladeZero/priority/generated/renderer.cpp`, `priority/pbz-image-memory.inc`, `priority/ui-full-preview.inc`, and the included `BuildDependencies/CommonFPS` license/notices. The reusable native PUI source subset is GPL-3.0-or-later. Copyright notices from the renderer are retained in `include/ps5-overlay.hpp`. The v0.1.0 drawing-only release did not include the reference loader; v0.2.0 includes the host subset listed below. Game handlers, branding/assets, and game networking remain excluded.


## Integrated host in v0.2.0

The library incorporates the narrow host subset from the supplied Phantom
Blade Zero v1.0.0/Common FPS snapshot used by the 13.60 first-menu experiment.
Source notices are preserved in `host/reference/`, including the GPL
shsrv components by John Törnblom. The original game receiver, gameplay
backend, input capture and artwork are excluded. Internal runtime paths
are isolated and the demo callback is replaced by the library's drawing
request host. Only the public PS5 Payload SDK is required for building.

## Controller input research (v0.3.0)

- [ps5-dualsense-overlay](https://github.com/erickdavestech/ps5-dualsense-overlay):
  prior art for read-only pad sampling from ShellUI.
- [SlipstreamCE PS5 findings](https://github.com/thelinkin3000/SlipstreamCE/blob/main/PS5_FINDINGS.md):
  controller record and button layout reference.
- [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk): stub libraries.

The input reader, session snapshots, edge tracker and demo here are new
minimal implementations. No game-input hooks are included.

## Native controller-focus lease

- **stupiditytries** — [Kabuki](https://github.com/stupiditytries/kabuki-ps5),
  GPL-3.0-or-later; native controller-focus lease and safe restoration logic.
- **kalkleven** — [Kabuki 13.60 port](https://github.com/kalkleven/kabuki-ps5-13.60),
  GPL-3.0-or-later; exact 13.60 fingerprints and owner observation, adapted
  from [capture-parent.inc](https://github.com/kalkleven/kabuki-ps5-13.60/blob/main/src/daemon/capture-parent.inc)
  (source blob `ee4e0b1f8b5e7c1c95c6e39e4fc80ed83b803239`).
- **NightFyre Frameworks** — portable lease state machine, watchdog lifecycle,
  overlay integration, input-release drain, tests and documentation.

The adapted source in `src/focus.cpp` and `src/FocusLease.hpp` retains
GPL-3.0-or-later licensing. Kabuki's separate PUI key-event interception,
game-specific code, artwork and plugins are not included.

## System overlay status observation

- [PS5Upload Play](https://github.com/phantomptr/ps5upload/blob/592ca51362fe22bdc11ca702890b7969c08d7a21/apps/play/src/ps5/main.cpp):
  PS5 system-service status query and overlaid/background flags.
- [Unofficial PS5 Stremio port](https://github.com/Sp9nky/unofficial-stremio-ps5-port/blob/b8444a661b0b304d1298463151065297840c15e9/gl/system_status.cpp):
  corroborating status record layout and conservative diagnostics.

NightFyre's overlay dismissal and deferred focus restoration are original
integrations. Neither app's code, UI, nor assets are included.
