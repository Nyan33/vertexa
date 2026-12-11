#!/usr/bin/env bash
# Build the isolated Android instrumentation probe, using the app's signer.
set -euo pipefail
A=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
SDK=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}
OUT=${OUT_DIR:-"$A/build"}
PLATFORM_JAR=${PLATFORM_JAR:-"$SDK/platforms/android-35/android.jar"}
TOOLS=${ANDROID_BUILD_TOOLS:-"$SDK/build-tools/35.0.0"}
JAVA=${JAVA_HOME:+$JAVA_HOME/bin/}
export PATH="${JAVA}:${PATH}"
WORK="$OUT/smoke-work"
mkdir -p "$WORK/classes" "$WORK/dex"
test -f "$OUT/Vertexa-Mobile.apk" || { echo "Build the app first." >&2; exit 1; }
"${JAVA}javac" --release 8 -Xlint:-options -classpath "$PLATFORM_JAR:$OUT/work/classes" \
    -d "$WORK/classes" "$A/src/test/java/com/vertexa/mobile/MobileSmoke.java"
mapfile -t classes < <(find "$WORK/classes" -type f -name '*.class' | sort)
"$TOOLS/d8" --min-api 26 --lib "$PLATFORM_JAR" --classpath "$OUT/work/classes" \
    --output "$WORK/dex" "${classes[@]}"
"$TOOLS/aapt2" link -I "$PLATFORM_JAR" --manifest "$A/src/test/AndroidManifest.xml" -o "$WORK/unsigned.apk"
(cd "$WORK/dex"; zip -q -0 "$WORK/unsigned.apk" classes.dex)
"$TOOLS/zipalign" -f 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
"$TOOLS/apksigner" sign --ks "${VERTEXA_KEYSTORE:-"$OUT/prototype.jks"}" \
    --ks-key-alias "${VERTEXA_KEY_ALIAS:-vertexamobile}" --ks-pass "pass:${VERTEXA_STORE_PASS:-android}" \
    --key-pass "pass:${VERTEXA_KEY_PASS:-android}" --out "$OUT/Vertexa-Mobile-Smoke.apk" "$WORK/aligned.apk"
