#!/usr/bin/env bash
# Signed app bundle (AAB) for Google Play from an existing build. Build first with
#   tools/uboros/build.sh <build folder> -DENABLE_SELF_UPDATE=OFF -DENABLE_STAGE_PROFILE=OFF
# Usage: tools/uboros/make_aab.sh <build folder> <versionCode> <versionName>
# Needs your own application id in UBOROS_APPLICATION_ID and the QT_ANDROID_KEYSTORE_*
# variables (docs/BUILDING.md), plus platform and build-tools 36 of the Android SDK.
# Output: <build folder>/uboros-dj-<versionCode>.aab
set -euo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
source "$HERE/env.sh"
[ $# -eq 3 ] || { sed -n '2,7s/^# //p' "${BASH_SOURCE[0]}"; exit 2; }
B=$(cd "$1" && pwd); VC=$2; VN=$3
APPID=${UBOROS_APPLICATION_ID:?set it to your own application id}
for v in PATH ALIAS STORE_PASS KEY_PASS; do
  v=QT_ANDROID_KEYSTORE_$v
  [ -n "${!v:-}" ] || { echo "$v is not set"; exit 1; }
done
AB=$B/android-build
cd "$AB"
# 1. models -> install-time asset pack (removed from the base module)
PACK=$AB/stems_pack
mkdir -p "$PACK/src/main/assets/stems"
for f in "$AB"/assets/stems/*.mnn; do
  [ -e "$f" ] || continue
  mv -f "$f" "$PACK/src/main/assets/stems/"
done
ls "$PACK"/src/main/assets/stems/*.mnn >/dev/null   # fail if no model
cat > "$PACK/build.gradle" <<'G'
apply plugin: 'com.android.asset-pack'
assetPack {
    packName = "stems_pack"
    dynamicDelivery {
        deliveryType = "install-time"
    }
}
G
echo "include ':stems_pack'" > "$AB/settings.gradle"
# 2. the build.gradle of the sources, not an older copy
cp "$UBOROS_SRC/packaging/android/build.gradle" "$AB/build.gradle"
# 3. targetSdk/compileSdk 36 (Play requirement since 2026-08-31)
sed -i 's/^androidCompileSdkVersion=.*/androidCompileSdkVersion=android-36/;s/^androidBuildToolsVersion=.*/androidBuildToolsVersion=36.0.0/;s/^qtTargetSdkVersion=.*/qtTargetSdkVersion=36/' gradle.properties
grep -q suppressUnsupportedCompileSdk gradle.properties || echo "android.suppressUnsupportedCompileSdk=36" >> gradle.properties
# 3b. Play policy: no self-update from outside Play, so no install permission and no updater
# class (nothing calls it when ENABLE_SELF_UPDATE=OFF).
sed -i '/REQUEST_INSTALL_PACKAGES/d' "$AB/AndroidManifest.xml"
if grep -q REQUEST_INSTALL_PACKAGES "$AB/AndroidManifest.xml"; then echo "ERROR: REQUEST_INSTALL_PACKAGES still in the manifest"; exit 1; fi
# 3c. Play policy: MANAGE_EXTERNAL_STORAGE (all files access) is only for file managers, backup apps and
# similar. A music library is read with READ_MEDIA_AUDIO (runtime permission); the app detects the missing
# permission in org.mixxx.StorageAccess and writes only to Music/Documents/Download.
# WRITE_EXTERNAL_STORAGE does nothing on the minSdk 34 of this build.
sed -i '/MANAGE_EXTERNAL_STORAGE/d;/WRITE_EXTERNAL_STORAGE/d' "$AB/AndroidManifest.xml"
if grep -q -E 'MANAGE_EXTERNAL_STORAGE|WRITE_EXTERNAL_STORAGE' "$AB/AndroidManifest.xml"; then echo "ERROR: all files access still in the manifest"; exit 1; fi
grep -q READ_MEDIA_AUDIO "$AB/AndroidManifest.xml" || \
  sed -i '0,/<uses-permission/s|<uses-permission|<uses-permission android:name="android.permission.READ_MEDIA_AUDIO"/>\n    <uses-permission|' "$AB/AndroidManifest.xml"
grep -q READ_MEDIA_AUDIO "$AB/AndroidManifest.xml" || { echo "ERROR: READ_MEDIA_AUDIO missing from the manifest"; exit 1; }
rm -f "$AB"/src/org/mixxx/AppUpdater.java
if grep -rq "AppUpdater" "$AB/src"; then echo "ERROR: AppUpdater still referenced in the Java sources"; exit 1; fi
# 4. bundle + sign
./gradlew bundleRelease "-PuborosApplicationId=$APPID" "-PuborosVersionCode=$VC" "-PuborosVersionName=$VN" -PuborosSign=1
OUT=$(ls build/outputs/bundle/release/*.aab | head -1)
cp "$OUT" "$B/uboros-dj-$VC.aab"
echo "AAB: $B/uboros-dj-$VC.aab"
