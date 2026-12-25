# Building the Android app

This is the build used for the released app: a CMake build of the Mixxx tree for Android 14 or later, 64-bit ARM (arm64-v8a),
on an x86_64 Linux computer, with Qt 6.9 and NDK 27. The scripts are in [`tools/uboros`](../tools/uboros).
You need about 25 GB of free disk space: the dependencies alone are a 3.5 GB download and 12 GB unpacked.

## 1. Sources

The scripts are in `main`, the code of the app is in `feat/android-amidi`. Put the second one next to the first and tell the scripts where it is:

```sh
git clone https://github.com/scozzadroid-cpu/Uboros-DJ.git
cd Uboros-DJ
git worktree add ../uboros-android feat/android-amidi
export UBOROS_SRC=$(realpath ../uboros-android)
```

Version 1.18 is commit `3e535767d9` of that branch (`git -C ../uboros-android checkout 3e535767d9`).

## 2. Tools

JDK 17, CMake 3.21 or later, Ninja, curl, git and the Android SDK with these packages:

```sh
sdkmanager "platform-tools" "platforms;android-35" "build-tools;35.0.0" "ndk;27.2.12479018"
```

[`tools/uboros/env.sh`](../tools/uboros/env.sh) looks for them in the usual places (`~/Android/Sdk`, `/usr/lib/jvm/java-17-openjdk-amd64`).
If yours are somewhere else, export `ANDROID_SDK` and `JAVA_HOME`.
The dependencies (Qt, FFmpeg and the other libraries, built by the Mixxx project) are downloaded and checked by the build script the first time.

## 3. Your signing key

Android only installs signed apps. Create **your own** key and export these variables; without them the APK comes out unsigned.

```sh
keytool -genkeypair -keystore ~/uboros.keystore -alias uboros -keyalg RSA -keysize 4096 -validity 10000
export QT_ANDROID_KEYSTORE_PATH=~/uboros.keystore
export QT_ANDROID_KEYSTORE_ALIAS=uboros
read -rsp "Password: " QT_ANDROID_KEYSTORE_STORE_PASS && export QT_ANDROID_KEYSTORE_STORE_PASS
export QT_ANDROID_KEYSTORE_KEY_PASS=$QT_ANDROID_KEYSTORE_STORE_PASS
```

An app signed with your key can't be installed over the released one. To keep both on the phone, add
`-DUBOROS_APPLICATION_ID=your.own.id` in step 5.

## 4. Stem separation (optional)

Skip this step and the app still plays files with ready-made stems, but it can't split a track.
Otherwise it needs [MNN](https://github.com/alibaba/MNN) 3.6.2 built for Android:

```sh
git clone --depth 1 --branch 3.6.2 https://github.com/alibaba/MNN.git ../MNN
source tools/uboros/env.sh
cmake -S ../MNN -B ../MNN/build-android -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-34 -DANDROID_STL=c++_static \
  -DMNN_OPENCL=ON -DMNN_VULKAN=ON -DMNN_SEP_BUILD=OFF -DMNN_USE_LOGCAT=OFF \
  -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384
cmake --build ../MNN/build-android --target MNN
export MIXXX_MNN_DIR=$(realpath ../MNN)
```

and the networks, which are not in this repository because of their size:

| Variable | Network |
|---|---|
| `MIXXX_STEM_MODEL` | The main one, from htdemucs: `uboros_stem_live_v1.mnn` in the release [stem-live-v1](../../../releases/tag/stem-live-v1), together with the recipe to make it again. The one in the APK is the same network with a few layers rewritten to run faster. |
| `MIXXX_STEM_LIGHT_MODEL` | Optional, for slower phones: Spleeter 4 stems. |
| `MIXXX_STEM_BEST_MODEL` | Optional, better quality while no deck plays: SCNet small. |

```sh
curl -fLo ../uboros_stem_live_v1.mnn https://github.com/scozzadroid-cpu/Uboros-DJ/releases/download/stem-live-v1/uboros_stem_live_v1.mnn
export MIXXX_STEM_MODEL=$(realpath ../uboros_stem_live_v1.mnn)
```

For the two optional ones the shapes of the inputs and outputs are written in `src/stems/spleeter.h` and `src/stems/scnet.h`; the scripts that convert them
are not here yet. The licences of the networks are in [NOTICE.md](../NOTICE.md).

## 5. Build

```sh
tools/uboros/build.sh ../build-uboros -DENABLE_SELF_UPDATE=OFF
adb install ../build-uboros/android-build/mixxx.apk
```

`ENABLE_SELF_UPDATE=OFF` leaves out the check for updates, which offers the released APK: with another key it could not be installed.

Before compiling, the script reads all the QML files with `qmlformat`: they are packaged as they are, and a syntax error would only show up on the phone as an empty window.
It also patches PortAudio once inside the dependencies ([`tools/uboros/portaudio-oboe`](../tools/uboros/portaudio-oboe)), so that the main and the headphones can go to two different devices.

## App bundle for Google Play

[`tools/uboros/make_aab.sh`](../tools/uboros/make_aab.sh) turns a build into a signed `.aab`; how to use it is written at the top of the script.

## Linux, Windows and macOS

Those packages come from the branch [`desktop-1.18`](../../../tree/desktop-1.18) and are built like Mixxx: see [its instructions](https://github.com/mixxxdj/mixxx/wiki#compile-mixxx-from-source-code).
The options we use are in `.github/workflows/desktop.yml` of that branch.
