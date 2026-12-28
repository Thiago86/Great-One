#!/usr/bin/env bash
# Whether the programs inside this fork's APK can start: every name bb-probe and the libraries of the runtime archive need must be
# in the archive itself or in Android. The archive is the original project's with some files of ours in it, so a build folder where
# everything fits says nothing: version 17 had a bb-probe that asked libbbcpu.so for a function only our own libbbcpu.so has, and
# Android's linker refused to start it ("CANNOT LINK EXECUTABLE").
#
# usage: tools/android/check_nosso_apk.sh <apk>        (build_nosso_apk.sh runs it before it signs)
set -euo pipefail
apk=$(realpath "$1"); cd -- "$(dirname -- "$0")/../.."
ndk=${BB_NDK:-$PWD/.local-deps/android/sdk/ndk/29.0.14206865}
llvm=$(echo "$ndk"/toolchains/llvm/prebuilt/*/bin); stubs=${llvm%/bin}/sysroot/usr/lib/aarch64-linux-android/${BB_ANDROID_API:-30}
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
unzip -p "$apk" assets/runtime.payload | tar -xzf - -C "$work"
defined() { "$llvm/llvm-nm" -D --defined-only "$1" | awk 'NF>=3{print $3}' | sed 's/@.*//'; }
mapfile -t files < <(find "$work/bbport/bionic/bin" "$work/bbport/bionic/lib" -type f | sort)
{ for f in "${files[@]}"; do "$llvm/llvm-readelf" -h "$f" >/dev/null 2>&1 && defined "$f"; done
  for lib in libc libm libdl liblog libandroid libnativewindow; do defined "$stubs/$lib.so"; done; } | sort -u > "$work/there"
fail=0 checked=0
for f in "${files[@]}"; do
    "$llvm/llvm-readelf" -h "$f" >/dev/null 2>&1 || continue
    checked=$((checked + 1))
    # U: must be found. Weak ones (w, v) may be missing.
    missing=$("$llvm/llvm-nm" -D --undefined-only "$f" | awk '$1=="U"{print $2}' | sed 's/@.*//' | sort -u | comm -23 - "$work/there")
    [[ -z $missing ]] || { echo "${f#"$work"/}: nothing in the APK has: $(echo $missing)" >&2; fail=1; }
done
[[ $checked -ge 4 ]] || { echo "Only $checked programs found in the runtime archive" >&2; exit 1; }
[[ $fail == 0 ]] || exit 1
echo "Runtime archive: all names of its $checked programs and libraries are there"
