#!/usr/bin/env bash
# This fork's APK. It installs beside the original app (package com.ducvd89.bloodborne.nosso): the original project's
# APK of the same version gives its game-free assets and libraries; libbbgpu.so, bb-probe, the launcher, the app's side of
# the frame path (libbbpresent.so) and the Java app are built from this tree.
#
# Before it: build_bionic_deps.sh (NDK, SDK) and build_bionic.sh (out/bionic). The original APK is on
# https://github.com/ducvd89/Bloodborne-Android/releases, the version of tools/android/frontend/AndroidManifest.xml.
#
# usage: build_nosso_apk.sh <original.apk> <build number> <out.apk>
#   BBGPU, BBPROBE        other files than out/bionic/gpu/libbbgpu.so and out/bionic/bin/bb-probe
#   NOSSO_KEYSTORE        the signing key (alias nosso), with NOSSO_KEYSTORE_PASS_FILE, a file holding its password.
#                         Without it a development key is made in .local-deps. Android installs an update only over a
#                         build signed with the same key: keep the key, and never commit it.
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
[[ $# == 3 && $2 =~ ^[1-9][0-9]*$ ]] || { sed -n '9,14s/^# \{0,1\}//p' "$0" >&2; exit 2; }
official=$(realpath "$1") number=$2 apk=$(realpath -m "$3")
sdk=${BB_ANDROID_SDK:-$PWD/.local-deps/android/sdk}; bt=$sdk/build-tools/35.0.0; jar=$sdk/platforms/android-35/android.jar
ndk=${BB_NDK:-$PWD/.local-deps/android/sdk/ndk/29.0.14206865}
gpu=$(realpath "${BBGPU:-out/bionic/gpu/libbbgpu.so}") probe=$(realpath "${BBPROBE:-out/bionic/bin/bb-probe}")
pkg=com.ducvd89.bloodborne.nosso
manifest=tools/android/frontend/AndroidManifest.xml
version=$(sed -n 's/.*android:versionName="\([^"]*\)".*/\1/p' "$manifest")
theirs=$("$bt/aapt" dump badging "$official" | sed -n "s/^package:.* versionName='\([^']*\)'.*/\1/p")
[[ $theirs == "$version" ]] || { echo "The original APK is version $theirs, this source is $version" >&2; exit 1; }

out=$PWD/out/nosso; rm -rf "$out"; mkdir -p "$out"/{official,classes,dex,res} "$(dirname "$apk")"
unzip -q "$official" -d "$out/official"
cp -r "$out/official/assets" "$out/official/lib" "$out/"
strip=$(echo "$ndk"/toolchains/llvm/prebuilt/*/bin/llvm-strip)
"$strip" --strip-debug -o "$out/libbbgpu.so" "$gpu"
"$strip" --strip-debug -o "$out/bb-probe" "$probe"
# The app's side of the frame path (as in build_frontend.sh): it tells the game when the display took each frame.
"${strip%/*}/aarch64-linux-android28-clang" -fuse-ld=lld -std=c11 -O2 "-ffile-prefix-map=$PWD=." -Wall -Wextra -Werror \
    -fPIC -shared -Wl,-soname,libbbpresent.so -Wl,-z,max-page-size=16384 -Itools/android/present \
    tools/android/frontend/jni/bbpresent/bbpresent.c -landroid -llog -lnativewindow -o "$out/lib/arm64-v8a/libbbpresent.so"
"$strip" --strip-debug "$out/lib/arm64-v8a/libbbpresent.so"
# The runtime archive: the original's, with our three files in the place of its own.
python3 -I - "$out" <<'PY'
import hashlib, io, sys, tarfile
out = sys.argv[1]
new = {'bbport/bionic/lib/libbbgpu.so': open(out + '/libbbgpu.so', 'rb').read(),
       'bbport/bionic/bin/bb-probe': open(out + '/bb-probe', 'rb').read(),
       'bbport/run-bionic.sh': open('tools/android/run-bionic.sh', 'rb').read()}
buf = io.BytesIO(); hit = 0
with tarfile.open(out + '/official/assets/runtime.payload') as src, \
     tarfile.open(fileobj=buf, mode='w:gz', compresslevel=6, format=tarfile.PAX_FORMAT) as dst:
    for m in src:
        data = src.extractfile(m).read() if m.isfile() else None
        if m.name in new:
            data, hit = new[m.name], hit + 1
            m.size = len(data)
        dst.addfile(m, io.BytesIO(data) if data is not None else None)
assert hit == len(new), 'the original runtime archive lacks a file this build replaces'
open(out + '/assets/runtime.payload', 'wb').write(buf.getvalue())
open(out + '/assets/runtime.sha256', 'w').write(hashlib.sha256(buf.getvalue()).hexdigest() + '\n')
PY
# The Adreno 8xx driver of this fork (BundledDrivers.java), pinned and checked, and its notice.
bash tools/android/fetch_bundled_drivers.sh Turnip_Gen8_V37.zip
cp .local-deps/android/drivers/Turnip_Gen8_V37.zip "$out/assets/drivers/"
{ printf '\n================================================================================\nThis fork: https://github.com/Thiago86/Great-One\n================================================================================\n'
  sed -n '/^GPU drivers bundled/,/^The Mesa license text follows/p' tools/android/frontend/DRIVERS_NOTICE.txt | sed '$d'
} >> "$out/assets/THIRD_PARTY_LICENSES.txt"
cp -r tools/android/frontend/res/. "$out/res/"
# The launcher icon, as the original APK carries it.
icon=$(unzip -Z1 "$official" | grep -E '^res/drawable[^/]*/icon\.png$' | head -1 || true)
if [[ -n $icon ]]; then
    rm -f "$out/res/drawable/icon.xml"; mkdir -p "$out/res/drawable"; cp "$out/official/$icon" "$out/res/drawable/icon.png"
fi
# Another package, so both apps can be installed. The version code only grows with the build number.
sed -e "s/package=\"com.ducvd89.bloodborne\"/package=\"$pkg\"/" \
    -e "s/android:authorities=\"com.ducvd89.bloodborne.reports\"/android:authorities=\"$pkg.reports\"/" \
    -e "s/android:taskAffinity=\"com.ducvd89.bloodborne.atlas\"/android:taskAffinity=\"$pkg.atlas\"/" \
    -e "s/android:versionName=\"[^\"]*\"/android:versionName=\"$version-nosso.$number\"/" \
    -e "s/android:versionCode=\"[^\"]*\"/android:versionCode=\"$((46 + number))\"/" \
    "$manifest" > "$out/AndroidManifest.xml"
grep -q "package=\"$pkg\"" "$out/AndroidManifest.xml" && grep -q "$version-nosso.$number" "$out/AndroidManifest.xml" \
    || { echo "The manifest did not take the package or the version" >&2; exit 1; }
libs=$PWD/.local-deps/android/steam-libs
[[ -f $libs/jars.txt ]] || bash tools/android/fetch_steam_libs.sh
mapfile -t jars < <(sed "s|^|$libs/jars/|" "$libs/jars.txt")
mapfile -t src < <(find tools/android/frontend/src -name '*.java')
javac -nowarn --release 8 -classpath "$jar:$(IFS=:; echo "${jars[*]}")" -d "$out/classes" "${src[@]}"
mapfile -t cls < <(find "$out/classes" -name '*.class')
"$bt/d8" --release --min-api 28 --lib "$jar" --output "$out/dex" "${cls[@]}" "${jars[@]}"
"$bt/aapt" package -f -M "$out/AndroidManifest.xml" -S "$out/res" -A "$out/assets" -I "$jar" -0 payload -0 zip -F "$out/unsigned.apk"
python3 -I - "$out" <<'PY'
import sys, zipfile
from pathlib import Path
out = Path(sys.argv[1])
with zipfile.ZipFile(out/'unsigned.apk','a',compression=zipfile.ZIP_DEFLATED) as z:
    for p in sorted((out/'dex').glob('*.dex')): z.write(p,p.name)
    for p in sorted((out/'lib').rglob('*.so')): z.write(p,str(p.relative_to(out)))
PY
"$bt/zipalign" -f 4 "$out/unsigned.apk" "$out/aligned.apk"
if [[ -n ${NOSSO_KEYSTORE:-} ]]; then
    [[ -f $NOSSO_KEYSTORE && -f ${NOSSO_KEYSTORE_PASS_FILE:-} ]] \
        || { echo "NOSSO_KEYSTORE and NOSSO_KEYSTORE_PASS_FILE must name the key and the file with its password" >&2; exit 1; }
    sign=(--ks "$NOSSO_KEYSTORE" --ks-pass "file:$NOSSO_KEYSTORE_PASS_FILE" --ks-key-alias nosso)
else
    key=$PWD/.local-deps/android/nosso-dev.keystore
    [[ -f $key ]] || keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias nosso \
        -dname 'CN=Great-One development build' -keyalg RSA -keysize 2048 -validity 10000
    sign=(--ks "$key" --ks-pass pass:android --key-pass pass:android)
fi
"$bt/apksigner" sign "${sign[@]}" --out "$apk" "$out/aligned.apk"
"$bt/apksigner" verify "$apk"
echo "APK: $apk ($version-nosso.$number)"
