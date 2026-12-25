# Settings of the Android build. Source this file, or let build.sh do it.
# Every value can be set before; these are only the defaults.

# Source tree to build: the one these scripts are in
_uboros_tools=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
export UBOROS_SRC=${UBOROS_SRC:-$(cd "$_uboros_tools/../.." && pwd)}
unset _uboros_tools

export JAVA_HOME=${JAVA_HOME:-/usr/lib/jvm/java-17-openjdk-amd64}
export ANDROID_SDK=${ANDROID_SDK:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}
export ANDROID_SDK_ROOT=$ANDROID_SDK
export ANDROID_NDK_HOME=${ANDROID_NDK_HOME:-$ANDROID_SDK/ndk/27.2.12479018}
export PATH=$JAVA_HOME/bin:$PATH

# Dependencies of Mixxx for Android, Qt included (3.5 GB, 12 GB unpacked).
# build.sh downloads them the first time.
export BUILDENV_NAME=${BUILDENV_NAME:-mixxx-deps-2.7-arm64-android-36b8ec0}
export BUILDENV_SHA256=${BUILDENV_SHA256:-2e8de8c264ece2bcbe989c3da0f4e1e90b78331e0f625127d8e95b4303d88a2e}
export BUILDENV_URL=${BUILDENV_URL:-https://downloads.mixxx.org/dependencies/2.7/Linux/$BUILDENV_NAME.zip}
export BUILDENV_BASEPATH=${BUILDENV_BASEPATH:-$UBOROS_SRC/buildenv}
export MIXXX_VCPKG_ROOT=${MIXXX_VCPKG_ROOT:-$BUILDENV_BASEPATH/$BUILDENV_NAME}
export VCPKG_TARGET_TRIPLET=arm64-android

# Yours to set, see docs/BUILDING.md:
#   signing:         QT_ANDROID_KEYSTORE_PATH, QT_ANDROID_KEYSTORE_ALIAS,
#                    QT_ANDROID_KEYSTORE_STORE_PASS, QT_ANDROID_KEYSTORE_KEY_PASS
#   stem separation: MIXXX_MNN_DIR, MIXXX_STEM_MODEL,
#                    MIXXX_STEM_LIGHT_MODEL, MIXXX_STEM_BEST_MODEL
