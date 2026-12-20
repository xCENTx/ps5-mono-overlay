#!/usr/bin/env bash
# Build the resident image, then embed it in the consumer static archive.
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"
: "${PS5_PAYLOAD_SDK:?Set PS5_PAYLOAD_SDK to your existing PS5 Payload SDK}"
sdk="$(cd -- "$PS5_PAYLOAD_SDK" && pwd)"
v="$root/host/reference"
g="$v/generated"
b="$root/build/host"
mkdir -p "$b" "$root/lib"
flags=(-O2 -Wall -Wextra -ffunction-sections -fdata-sections
    -I"$root/include" -I"$root/src" -I"$g" -I"$v" -I"$v/deps" -I"$v/deps/shellui_payload" -I"$v/shsrv")
bash "$sdk/bin/prospero-clang++" "${flags[@]}" -std=c++20 -DPBZ_FD_BRIDGE_RENDERER=1 \
    -fPIC -shared -fvisibility=hidden "$g/renderer.cpp" "$g/renderer-entry.cpp" \
    "$v/pbz-fd-bridge.cpp" "$root/src/ps5-overlay.cpp" \
    -Wl,--gc-sections,-Bsymbolic,-e,elf_main,-soname,libNightFyreOverlay.so,-z,now,--hash-style=sysv,--unresolved-symbols=ignore-all \
    -lkernel_sys -lSceLibcInternal -lSceNet -lScePad -lSceUserService -o "$b/renderer.elf"
python3 "$v/embed_binary.py" "$b/renderer.elf" "$b/renderer-blob.cpp"
bash "$sdk/bin/prospero-clang" "${flags[@]}" -c "$g/stable_elfldr_bridge.c" -o "$b/bridge.o"
bash "$sdk/bin/prospero-clang" "${flags[@]}" -c "$v/shsrv/pt.c" -o "$b/pt.o"
objects=("$b/bridge.o" "$b/pt.o")
for source in "$root/src/client.cpp" "$root/src/focus.cpp" "$v/pbz-fd-bridge.cpp" "$b/renderer-blob.cpp" \
    "$g/shellui_injector.cpp" "$g/shellui_hook_controller.cpp" "$g/stable_shellui_injector.cpp" \
    "$g/remote_call.cpp" "$v/deps/stable_sampler/proc_rw_v960.cpp"; do
    name="$(basename "$source" .cpp)"
    bash "$sdk/bin/prospero-clang++" "${flags[@]}" -std=c++20 \
        -DCOMMON_FPS_V121=1 -DCOMMON_FPS_DIAGNOSTIC_SYSCTL_ONLY=1 -c "$source" -o "$b/$name.o"
    objects+=("$b/$name.o")
done
"${AR:-ar}" rcs "$b/libps5-overlay.a" "${objects[@]}"
cp "$b/libps5-overlay.a" "$root/lib/libps5-overlay.a"
echo "Built lib/libps5-overlay.a (self-contained host + client)"
