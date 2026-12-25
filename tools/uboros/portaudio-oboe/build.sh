#!/usr/bin/env bash
# Rebuilds pa_oboe.cpp.o of the PortAudio in the Mixxx Android dependencies with
# 0005-oboe-real-device-id.patch and puts it into libportaudio.a (release and
# debug), plus the pa_oboe.h header. The rest of the library is the original.
#
# Why: the Oboe host API of the dependencies (0004-Add-Android-OBOE.patch, from
# mixxxdj/vcpkg like 0001-0003) passed the PortAudio index of a device to Oboe's
# setDeviceId as if it were the Android id, so Android chose the output by itself:
# two outputs on two devices (e.g. main on a Bluetooth speaker, headphones on the
# DJ controller) were impossible. The patch registers the real id
# (PaOboe_RegisterDeviceWithId), fixes a heap overflow in the device name copy and
# an unchecked open in tryStream, and adds PaOboe_GetOutputLatencyMs /
# PaOboe_GetOutputDeviceId.
#
# Called by ../build.sh when the library is not patched yet.
set -euo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
source "$HERE/../env.sh"
E=$MIXXX_VCPKG_ROOT/installed/arm64-android
T=$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin

W=$(mktemp -d "${TMPDIR:-/tmp}/pa-oboe.XXXXXX")
trap 'rm -rf "$W"' EXIT
# Same source as the vcpkg port (portfile REF + SHA512)
curl -sSfL -o "$W/pa.tar.gz" \
  https://codeload.github.com/PortAudio/portaudio/tar.gz/b0cc303e95fdb7c6c953337051378071c9043e88
echo "fa7b40604ed97c1c5157c4faeb2188e7bbbddd06752811ff8d3facd30151e2f9104737210b7df21cf0f5c0661b28eb6db9b51da09cf015924b4e56835c111c46  $W/pa.tar.gz" | sha512sum -c --quiet
mkdir "$W/src"
tar xzf "$W/pa.tar.gz" -C "$W/src" --strip-components=1
for p in "$HERE"/*.patch; do
  (cd "$W/src" && git apply --whitespace=nowarn "$p")
done

# Flags of the vcpkg build (triplet arm64-android, API 35, Release / Debug)
common=(--target=aarch64-none-linux-android35 --sysroot="$T/../sysroot"
  -DPA_LITTLE_ENDIAN -DPA_USE_OBOE=1
  -I"$W/src/include" -I"$W/src/src/common" -I"$W/src/src/os/unix" -isystem "$E/include"
  -DANDROID -fdata-sections -ffunction-sections -funwind-tables -fstack-protector-strong
  -no-canonical-prefixes -D_FORTIFY_SOURCE=2 -Wformat -Werror=format-security -fPIC -pthread)
mkdir "$W/rel" "$W/dbg"
"$T/clang++" "${common[@]}" -O3 -DNDEBUG -c "$W/src/src/hostapi/oboe/pa_oboe.cpp" -o "$W/rel/pa_oboe.cpp.o"
"$T/clang++" "${common[@]}" -O0 -g -DPA_ENABLE_DEBUG_OUTPUT -c "$W/src/src/hostapi/oboe/pa_oboe.cpp" -o "$W/dbg/pa_oboe.cpp.o"

cp "$E/lib/libportaudio.a" "$W/rel/libportaudio.a"
cp "$E/debug/lib/libportaudio.a" "$W/dbg/libportaudio.a"
for d in rel dbg; do
  (cd "$W/$d" && "$T/llvm-ar" r libportaudio.a pa_oboe.cpp.o)
  # (no grep -q in a pipe: with pipefail the early exit fails the pipe)
  symbols=$("$T/llvm-nm" "$W/$d/libportaudio.a")
  [[ $symbols == *" T PaOboe_RegisterDeviceWithId"* ]] || { echo "missing symbol in $d/libportaudio.a"; exit 1; }
done
cp "$W/rel/libportaudio.a" "$E/lib/libportaudio.a"
cp "$W/dbg/libportaudio.a" "$E/debug/lib/libportaudio.a"
cp "$W/src/include/pa_oboe.h" "$E/include/pa_oboe.h"
echo "patched PortAudio installed in $E"
