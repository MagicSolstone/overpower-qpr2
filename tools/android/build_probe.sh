#!/bin/sh
# Builds dist/overpower-memory-probe.apk on Linux; see docs/arm64.md.
# ANDROID_HOME holds the unpacked NDK, build tools and platform.
set -e
here=$(cd "$(dirname "$0")" && pwd)
sdk=${ANDROID_HOME:-/root/android}
ndk=$sdk/android-ndk-r27c/toolchains/llvm/prebuilt/linux-x86_64/bin
tools=$sdk/android-15
jar=$sdk/android-35/android.jar
key=$sdk/debug.keystore
work=$(mktemp -d)
mkdir -p "$work/lib/arm64-v8a" "$work/classes" "$here/../../dist"

"$ndk/aarch64-linux-android26-clang" -O2 -Wall -shared -fPIC -Wl,-z,max-page-size=16384 \
    -Dmain=probe_main -o "$work/lib/arm64-v8a/libprobe.so" \
    "$here/memory_probe.c" "$here/probe_app.c"
javac -Xlint:-options -source 8 -target 8 -classpath "$jar" -d "$work/classes" "$here/Probe.java"
"$tools/d8" --min-api 26 --lib "$jar" --output "$work" $(find "$work/classes" -name '*.class')
"$tools/aapt2" link -I "$jar" --manifest "$here/AndroidManifest.xml" -o "$work/app.apk"
(cd "$work" && zip -q app.apk classes.dex lib/arm64-v8a/libprobe.so)
"$tools/zipalign" -f 4 "$work/app.apk" "$work/aligned.apk"

# A throwaway key: Android installs nothing unsigned. Not for releases.
[ -f "$key" ] || keytool -genkeypair -keystore "$key" -storepass android -keypass android \
    -alias debug -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug" >/dev/null 2>&1
out=$here/../../dist/overpower-memory-probe.apk
"$tools/apksigner" sign --ks "$key" --ks-pass pass:android --v4-signing-enabled false \
    --out "$out" "$work/aligned.apk"
"$tools/apksigner" verify "$out"
rm -r "$work"
echo "built dist/overpower-memory-probe.apk"
