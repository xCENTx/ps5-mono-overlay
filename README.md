# ps5-overlay

`ps5-overlay` is a lightweight C++ rendering library for native PlayStation 5 homebrew UI development, designed to complement the [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk).

It provides a small immediate-style drawing API over ShellUI's retained-mode PUI widgets. Submit rectangles and text each frame; the library creates or updates the underlying native widgets for you.

**Version:** 0.1.0 (experimental, host-tested only).

## Features

- Single-header source integration, or optional static-library build
- Rectangle and text rendering with RGBA colors
- Stable widget IDs, submission order (z-order), and cached property updates
- Automatic cleanup on scene replacement, empty frames, and explicit shutdown
- No game-specific code, controller interception, external debug service, or network protocol
- Host-side mock tests with no PS5 SDK required

## Requirements

- C++20
- Public PS5 Payload SDK for console builds
- An existing compatible native **ShellUI renderer host** with a Mono-attached UI-thread callback, and access to the host's Mono symbols

This is the rendering library only. The object/archive is **not** a standalone payload, and ordinary external trainer ELF processes cannot directly render into ShellUI. Establishing the host is a separate firmware-dependent task. Neither a ShellUI loader nor a callback installation mechanism is included.

## Quick example

Include the header:

```cpp
#include "ps5-overlay.hpp"

// Called from the existing ShellUI host's UI-thread update callback.
bool Render()
{
    using namespace NF::Overlay;

    if (!BeginFrame())
        return false;

    DrawRect("background", 80, 90, 360, 150, {17, 23, 31, 230});
    DrawRect("highlight", 86, 138, 348, 34, {37, 86, 148, 255});
    DrawText("title", 92, 100, "NightFyre", 24);
    DrawText("option1", 92, 144, "Demo option", 20);

    return EndFrame();
}
```

Every draw command has a unique ID within its frame. If the same IDs and ordering are submitted next frame, the native widgets are reused. An empty frame hides everything. Call `NF::Overlay::Shutdown()` on that UI thread before ending the callback; if it returns false, keep the host alive and retry cleanup. The library must not be called concurrently.

### Installation: single header

Copy `include/ps5-overlay.hpp` into your project. In exactly **one** dedicated `.cpp` file (with no prior inclusion of the header), define the implementation macro:

```cpp
#define PS5_OVERLAY_IMPLEMENTATION
#include "ps5-overlay.hpp"
```

Other source files use only `#include "ps5-overlay.hpp"`. This follows the same single-header convention as [exController](https://github.com/NightFyre/exController). Keep the implementation in a separate translation unit to avoid conflicts with the host's private Mono type declarations.

### Installation: static archive

```sh
export PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk
make
```

Build output: `lib/libps5-overlay.a`. Include `include/` and add the archive to the existing ShellUI renderer host's link step **after** its object files. The Mono imports are supplied by that host, not by this library. Do not define `PS5_OVERLAY_IMPLEMENTATION` if linking the archive.

Source integration is equivalent: compile `src/ps5-overlay.cpp` with `-Iinclude` (and position-independent code for a shared renderer host).

## API overview

| Function | Purpose |
| --- | --- |
| `BeginFrame()` | Begin a fresh command list |
| `DrawRect(id, x, y, w, h, color)` | Submit a filled RGBA rectangle |
| `DrawText(id, x, y, text, size, color)` | Submit a text label |
| `EndFrame()` | Resolve the current scene, synchronize and render widgets |
| `CancelFrame()` | Discard a pending frame without changing visible widgets |
| `Shutdown()` | Remove all owned widgets and release handles |
| `GetLastError()` | Return the most recent API error |
| `GetErrorString(error)` | Describe the error |

See [USAGE.md](USAGE.md) for the frame lifecycle, IDs, examples and current limitations.

## Tests

Linux/macOS with a standard C++20 compiler:

```sh
make host-test
```

Windows (Visual Studio x64 developer command prompt):

```bat
mkdir build
cl /nologo /std:c++20 /EHsc /W4 /WX /Iinclude src\ps5-overlay.cpp tests\MockPui.cpp examples\demo.cpp /Fe:build\host-test.exe /Fo:build\
build\host-test.exe
```

Tests exercise widget creation, caching, dynamic text/font/color, PNG texture encoding, command bounds and invalid frames, ordering, scene replacement, empty frames, cleanup and native-call failures using a mock Mono/PUI runtime. This is **not a PS5 emulator**. The source compiled and passed on Windows with MSVC; the public PS5 SDK build and hardware validation remain pending.

## Related projects

| Project | Description |
| --- | --- |
| [ps5-memory](https://github.com/NightFyre/ps5-memory) | Reusable PS5 memory utility library |
| [exMemory](https://github.com/NightFyre/exMemory) | Lightweight Windows external process utility |
| [exController](https://github.com/NightFyre/exController) | Single-header controller library |
| [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) | Public PS5 payload development SDK |

## Credits and license

Native PUI rendering implementation adapted from the open-source [Phantom Blade Zero v1.0.0](https://github.com/Ghozt910/Phantom-Blade-Zero/releases/tag/v1.0.0) renderer and its included [Common FPS](https://github.com/porhe911/Common-FPS-for-PS5) source snapshot. Original credits retained for porhe911, khalifa007 (SimpleFPS), erickdavestech, and upstream contributors; Phantom project and design by Ghozt910. No Phantom artwork or game functionality is included. Solid-color PNG textures are generated by this implementation.

GPL-3.0-or-later. See [LICENSE](LICENSE) and [CREDITS.md](CREDITS.md). Review the applicable license obligations before distributing a combined project.

---

### NightFyre Frameworks

Independent educational, research and homebrew development utility for authorized environments. Not affiliated with Sony Interactive Entertainment.
