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
minimal implementations. No game-input hooks or system focus changes
are included. Kabuki and ProsperoMenu provide references for a potential
future exclusive-focus implementation; those implementations are not
copied into this branch.
