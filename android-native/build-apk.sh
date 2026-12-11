#!/usr/bin/env bash
# Build the original C editor, not android/'s separate prototype.
set -euo pipefail
A=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
R=$(cd "$A/.." && pwd)
SDK=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}
OUT=${OUT_DIR:-"$A/build"}
PLATFORM_JAR=${PLATFORM_JAR:-"$SDK/platforms/android-35/android.jar"}
TOOLS=${ANDROID_BUILD_TOOLS:-"$SDK/build-tools/35.0.0"}
NDK=${ANDROID_NDK_HOME:-"$SDK/ndk/27.2.12479018"}
NDK_HOST=${VERTEXA_NDK_HOST:-linux-x86_64}
STRIP="$NDK/toolchains/llvm/prebuilt/$NDK_HOST/bin/llvm-strip"
JAVA=${JAVA_HOME:+$JAVA_HOME/bin/}
export PATH="${JAVA}:${PATH}"
WORK="$OUT/work"
rm -rf "$WORK/packed"
mkdir -p "$WORK/packed"
for ABI in ${VERTEXA_ABIS:-arm64-v8a x86_64}; do
    cmake -S "$R" -B "$WORK/$ABI" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-26
    cmake --build "$WORK/$ABI" -j "${VERTEXA_JOBS:-4}"
    mkdir -p "$WORK/packed/lib/$ABI"
    cp "$WORK/$ABI/libvertexa.so" "$WORK/packed/lib/$ABI/"
    "$STRIP" --strip-debug "$WORK/packed/lib/$ABI/libvertexa.so"
done
mkdir -p "$WORK/res/drawable-nodpi" "$WORK/classes" "$WORK/packed"
cp "$R/assets/brand/vertexa-256.png" "$WORK/res/drawable-nodpi/vertexa.png"
"$TOOLS/aapt2" compile --dir "$WORK/res" -o "$WORK/resources.zip"
"$TOOLS/aapt2" link -I "$PLATFORM_JAR" --manifest "$A/AndroidManifest.xml" -o "$WORK/unsigned.apk" "$WORK/resources.zip"
"${JAVA}javac" --release 8 -Xlint:-options -classpath "$PLATFORM_JAR" -d "$WORK/classes"     "$A"/java/com/vertexa/mobile/nativeport/*.java
mapfile -t classes < <(find "$WORK/classes" -name '*.class' | sort)
"$TOOLS/d8" --min-api 26 --lib "$PLATFORM_JAR" --output "$WORK/packed" "${classes[@]}"
(cd "$WORK/packed"; zip -q -0 "$WORK/unsigned.apk" classes.dex lib/*/*.so)
"$TOOLS/zipalign" -f -P 16 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
KEY=${VERTEXA_KEYSTORE:-"$OUT/prototype.jks"}
ALIAS=${VERTEXA_KEY_ALIAS:-vertexamobile}
if [[ ! -f "$KEY" ]]; then
    "${JAVA}keytool" -genkeypair -keystore "$KEY" -alias "$ALIAS" -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=Vertexa Native Preview" -storepass "${VERTEXA_STORE_PASS:-android}" -keypass "${VERTEXA_KEY_PASS:-android}"
fi
"$TOOLS/apksigner" sign --ks "$KEY" --ks-key-alias "$ALIAS" --ks-pass "pass:${VERTEXA_STORE_PASS:-android}" \
    --key-pass "pass:${VERTEXA_KEY_PASS:-android}" --out "$OUT/Vertexa-Native.apk" "$WORK/aligned.apk"
"$TOOLS/apksigner" verify --verbose "$OUT/Vertexa-Native.apk"
"$TOOLS/zipalign" -c -P 16 4 "$OUT/Vertexa-Native.apk"
