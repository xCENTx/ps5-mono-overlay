# Usage

## Integration model

Your own application controls state and decides what to display. The library only synchronizes the display list with native widgets:

```text
Application UI state
       |
BeginFrame / DrawRect / DrawText / EndFrame
       |
 ps5-overlay native PUI backend (existing ShellUI UI thread)
       |
 Game scene RootWidget -> ImageBox + Label
```

The library has no controller API, no trainer logic, no network service, no process-loading machinery and no own execution loop. The caller provides an existing compatible ShellUI UI-thread callback. Submitting draw commands in an arbitrary process cannot display the overlay; the PUI objects are local to the renderer host.

## Drawing rectangles and text

Coordinates are in the native logical UI canvas (the reference uses 1920 × 1080). Positions and sizes are floating-point values. RGBA uses 8-bit channels; `a=0` is transparent, `a=255` is opaque.

```cpp
using namespace NF::Overlay;

if (BeginFrame())
{
    DrawRect("window", 80, 90, 350, 180, {18, 24, 33, 240});
    DrawText("heading", 96, 106, "Diagnostics", 26, {255, 255, 255, 255});
    DrawText("status", 96, 150, "Renderer ready", 18, {100, 220, 180, 255});
    EndFrame();
}
```

`DrawRect` uses an embedded-at-runtime, generated 16 × 16 solid-color PNG stretched through a native `ImageBox`. `DrawText` uses a PUI `Label` and native font/color values. No artwork, image files, third-party image decoder or OpenGL/Vulkan dependency is required by this library.

## IDs and drawing order

- IDs are case-sensitive strings, unique in each frame. Use the same ID for the same visual object on subsequent frames.
- Submit back-to-front: background first, highlights next, text last. Later commands appear above earlier ones in the native widget tree.
- A changed position, rectangle color/size, label text/font/color updates the appropriate property without recreating the widget.
- Changed IDs, count, object type, order or root scene trigger an owned-widget rebuild to preserve z-order. Other ShellUI widgets are not removed.
- Submit the whole desired menu on each callback, not just changed items. The library does its own retained-mode caching.
- An empty valid frame removes all owned widgets (hide). A later frame rebuilds them (show).
- Limits per frame: 128 commands, ID length at most 47 bytes, text length at most 255 bytes, font size 1–128 logical units. Coordinates must be finite, rectangle dimensions strictly positive. Strings must be valid, null-terminated C strings; the library copies them during submission.

## Visual menu state

`examples/demo.cpp` provides a three-row menu with a highlight rectangle. Selection and a passive ON/OFF visual value are supplied by the caller:

```cpp
bool RenderDemo(bool visible, unsigned selected, bool enabled);

// Existing host UI callback, reading caller-owned state:
RenderDemo(true, 1, false);
```

The example does not consume any controller input or manipulate game state. It exists to illustrate composing your own menu with the primitives.

## Error handling

All frame, draw and shutdown operations return a boolean (except `CancelFrame`). EndFrame is the only frame operation that touches native PUI widgets. An invalid or duplicate-ID submission poisons the pending frame: `EndFrame()` returns false before mutating the last valid UI. Call `CancelFrame()` to abandon the frame intentionally.

```cpp
if (!NF::Overlay::EndFrame())
{
    const char* error = NF::Overlay::GetErrorString(NF::Overlay::GetLastError());
    // Log/report this using your host application's own facilities.
    (void)error;
}
```

If a native call fails during application, the library attempts to remove its own partial widgets; a cleanup failure is reported separately and must be retried on the UI thread. Unlike a submission-validation error, a native-call failure may remove the previously visible tree. A temporarily unavailable scene/runtime is not a successful frame; retry at the next host update. Do not use a busy loop on the UI thread.

## Cleanup

Stop submitting new frames; call `Shutdown()` on the same UI thread until it succeeds. Keep the caller's UI callback alive while cleanup is pending. Only after successful shutdown may the host itself terminate or stop dispatching to the library. No method unhooks, unloads or ends the existing host.

One library instance owns one set of widgets per loaded host component. Do not call it concurrently, from an external payload, or from a background receiver thread. Shut down before changing or destroying the managed host/domain. For another independent window, use distinct IDs in the same frame.

## Build integration with an existing native renderer

With the static archive, add its include and library paths to the **existing ShellUI host** build, not the trainer process:

```makefile
# Existing host's makefile:
OVERLAY_ROOT ?= ../ps5-overlay
CPPFLAGS += -I$(OVERLAY_ROOT)/include
LDLIBS += $(OVERLAY_ROOT)/lib/libps5-overlay.a
```

The existing host is responsible for the execution environment and Mono symbols. The library itself does not install the update callback. Alternatively copy the header and compile the implementation macro in your host's dedicated `.cpp` file.

## Reference and limitations

The supplied Phantom v1.0.0 source performs native rendering with Mono PUI `Label`, `ImageBox`, `Texture2D`, `ImageAsset`, `AppendChild` and `RemoveFromParent` calls. Its `draw_ghost_menu()` function in `priority/ui-full-preview.inc` retains widgets and applies changes from ShellUI `Application.Update`. Our implementation follows that rendering approach with a generic immediate-style submission API instead of its fixed game-specific menu. We use the managed invocation API for scalar property setters; the original used compiled direct thunks. Hardware behavior of this simplification needs validation.

The reference was reported working on firmware 13.60; this does not establish that ps5-overlay will work on that or any other firmware. The host mock is a lifecycle and API test. It is not evidence of a working PS5 display path, ABI compatibility, performance, or safety of any external loader.

Future rendering-only additions can include line/border helpers, clipping, text measurement and automatic layouts. Interactive controls, host integration, input dispatch and trainer IPC are intentionally outside the current rendering-only release.
