#!/usr/bin/env bash
# Builds the Android app.
# Usage: tools/uboros/build.sh <build folder> [cmake options...]
# Example: tools/uboros/build.sh ../build-uboros -DENABLE_SELF_UPDATE=OFF
# The APK is <build folder>/android-build/mixxx.apk. Settings: env.sh.
set -o pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
source "$HERE/env.sh"
[ $# -ge 1 ] || { sed -n '2,5s/^# //p' "${BASH_SOURCE[0]}"; exit 2; }
mkdir -p "$1" || exit 1
B=$(cd "$1" && pwd); shift

if [ ! -d "$MIXXX_VCPKG_ROOT" ]; then
  zip=$BUILDENV_BASEPATH/$BUILDENV_NAME.zip
  mkdir -p "$BUILDENV_BASEPATH" || exit 1
  if [ ! -f "$zip" ]; then
    echo "Downloading $BUILDENV_URL (3.5 GB)"
    curl -fL -C - -o "$zip.part" "$BUILDENV_URL" && mv "$zip.part" "$zip" || exit 1
  fi
  echo "$BUILDENV_SHA256  $zip" | sha256sum -c - || exit 1
  (cd "$BUILDENV_BASEPATH" && cmake -E tar xzf "$BUILDENV_NAME.zip") || exit 1
fi

# QML files are packaged as plain assets: a syntax error only shows up on the
# phone as an empty window. Parse them all first.
QMLFORMAT=$MIXXX_VCPKG_ROOT/installed/x64-linux-release/tools/Qt6/bin/qmlformat
if [ -x "$QMLFORMAT" ]; then
  bad=0
  while IFS= read -r -d '' f; do
    "$QMLFORMAT" "$f" >/dev/null 2>"$B/qmlcheck.txt" ||
      { echo "QML syntax error: $f"; grep -m3 Error "$B/qmlcheck.txt"; bad=1; }
  done < <(find "$UBOROS_SRC/res/qml" -name '*.qml' -print0)
  rm -f "$B/qmlcheck.txt"
  [ $bad -eq 0 ] || exit 1
fi

# The sources need a PortAudio that knows the real ids of the Android audio
# devices: the one in the dependencies is patched here, once.
PA_LIB=$MIXXX_VCPKG_ROOT/installed/arm64-android/lib/libportaudio.a
pa_symbols=$("$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm" "$PA_LIB" 2>/dev/null)
if [[ $pa_symbols != *PaOboe_RegisterDeviceWithId* ]]; then
  "$HERE/portaudio-oboe/build.sh" || exit 1
fi

stems=()
for v in MIXXX_MNN_DIR MIXXX_STEM_MODEL MIXXX_STEM_LIGHT_MODEL MIXXX_STEM_BEST_MODEL; do
  [ -n "${!v:-}" ] && stems+=("-D$v=${!v}")
done

# The APK only depends on the native library: QML-only changes (copied as
# assets) would not be packaged. Always rebuild it. androiddeployqt never
# removes libraries: one excluded later would stay in the APK.
rm -f "$B/android-build/mixxx.apk"
rm -rf "$B/android-build/libs"
cmake -S "$UBOROS_SRC" -B "$B" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$MIXXX_VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DBULK=ON -DQT6=ON -DQML=ON -DHID=ON \
  -DVCPKG_TARGET_TRIPLET=arm64-android -DVCPKG_DEFAULT_HOST_TRIPLET=x64-linux-release \
  -DCMAKE_SYSTEM_NAME=Android -DBUILD_TESTING=OFF -DBUILD_BENCH=OFF \
  -DFFMPEG=ON -DSTEM=ON "${stems[@]}" "$@" &&
  cmake --build "$B" || exit 1
ls -l "$B/android-build/mixxx.apk"
