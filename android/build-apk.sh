#!/usr/bin/env bash
# Builds one standalone prototype APK. No Gradle dependency resolution or network access.
set -euo pipefail
A=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
R=$(cd -- "$A/.." && pwd)
SDK=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}
OUT=${OUT_DIR:-"$A/build"}
PLATFORM_JAR=${PLATFORM_JAR:-"$SDK/platforms/android-35/android.jar"}
TOOLS=${ANDROID_BUILD_TOOLS:-"$SDK/build-tools/35.0.0"}
NDK=${ANDROID_NDK_HOME:-"$SDK/ndk/27.2.12479018"}
HOST=${ANDROID_NDK_HOST:-linux-x86_64}
TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/$HOST/bin"
JAVA=${JAVA_HOME:+$JAVA_HOME/bin/}
BUILD="$OUT/work"
API=26
test -f "$PLATFORM_JAR" || { echo "Install Android SDK Platform 35 (or set PLATFORM_JAR)." >&2; exit 1; }
test -x "$TOOLS/aapt2" || { echo "Install Android build-tools 35.0.0." >&2; exit 1; }
command -v "${JAVA}javac" >/dev/null || { echo "Set JAVA_HOME to a JDK (e.g. 21)." >&2; exit 1; }
export PATH="${JAVA}:${PATH}"
mkdir -p "$BUILD/classes" "$BUILD/dex" "$BUILD/packed" "$OUT"
"$TOOLS/aapt2" compile --dir "$A/src/main/res" -o "$BUILD/resources.zip"
"$TOOLS/aapt2" link -I "$PLATFORM_JAR" --manifest "$A/src/main/AndroidManifest.xml" \
    -o "$BUILD/resources.apk" "$BUILD/resources.zip"
mapfile -t sources < <(find "$A/src/main/java" -type f -name '*.java' | sort)
"${JAVA}javac" --release 8 -Xlint:-options -classpath "$PLATFORM_JAR" -d "$BUILD/classes" "${sources[@]}"
mapfile -t classes < <(find "$BUILD/classes" -type f -name '*.class' | sort)
"$TOOLS/d8" --min-api "$API" --lib "$PLATFORM_JAR" --output "$BUILD/dex" "${classes[@]}"
core=("$R/src/doc/doc.c" "$R/src/doc/io.c" "$R/src/doc/bitmap.c" "$R/src/doc/text.c"
      "$R/src/doc/rig_demo.c" "$R/src/brush/brush.c" "$R/src/brush/smart_shape.c" "$R/src/assets.c")
bridge=("$A/src/main/cpp/jni.c" "$A/src/main/cpp/preview.c" "$A/src/main/cpp/model.c" "$A/src/main/cpp/platform.c")
for pair in arm64-v8a:aarch64-linux-android x86_64:x86_64-linux-android; do
    abi=${pair%:*}; target=${pair#*:}; clang="$TOOLCHAIN/$target$API-clang"
    test -x "$clang" || { echo "Install Android NDK r27c (or set ANDROID_NDK_HOME)." >&2; exit 1; }
    mkdir -p "$BUILD/packed/lib/$abi"
    "$clang" -std=gnu17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-unused-function \
        -fPIC -ffunction-sections -fdata-sections -fvisibility=hidden -shared -Wl,--gc-sections \
        -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,-s \
        -I"$R/src" -I"$R/third_party" -DVX_ASSETS_DIR="\"$R/assets\"" \
        "${bridge[@]}" "${core[@]}" -lm -o "$BUILD/packed/lib/$abi/libvertexa_mobile.so"
done
cp "$BUILD/dex/classes.dex" "$BUILD/packed/classes.dex"
cp "$BUILD/resources.apk" "$BUILD/unsigned.apk"
(cd "$BUILD/packed"; zip -q -0 "$BUILD/unsigned.apk" classes.dex lib/*/*.so)
"$TOOLS/zipalign" -f -P 16 4 "$BUILD/unsigned.apk" "$BUILD/aligned.apk"
KEY=${VERTEXA_KEYSTORE:-"$OUT/prototype.jks"}
ALIAS=${VERTEXA_KEY_ALIAS:-vertexamobile}
if [[ ! -f $KEY ]]; then
    "${JAVA}keytool" -genkeypair -noprompt -storetype PKCS12 -keystore "$KEY" -alias "$ALIAS" \
        -storepass "${VERTEXA_STORE_PASS:-android}" -keypass "${VERTEXA_KEY_PASS:-android}" \
        -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=Vertexa Mobile Prototype"
fi
"$TOOLS/apksigner" sign --ks "$KEY" --ks-key-alias "$ALIAS" \
    --ks-pass "pass:${VERTEXA_STORE_PASS:-android}" --key-pass "pass:${VERTEXA_KEY_PASS:-android}" \
    --out "$OUT/Vertexa-Mobile.apk" "$BUILD/aligned.apk"
"$TOOLS/apksigner" verify --verbose "$OUT/Vertexa-Mobile.apk"
"$TOOLS/zipalign" -c -P 16 4 "$OUT/Vertexa-Mobile.apk"
echo "Android APK: $OUT/Vertexa-Mobile.apk"
