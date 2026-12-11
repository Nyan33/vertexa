#!/usr/bin/env bash
# Host probe of Android's actual touch router and Stage/Smart Shape code.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${OUT_DIR:-build-touch}"
mkdir -p "$out"
"${CC:-cc}" -D__ANDROID__ -std=gnu17 -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Itests/android_ndk_fake -Isrc -Ithird_party tests/android_touch_smart.c \
    src/brush/{brush,smart_shape}.c src/doc/doc.c -lm -o "$out/android_touch_smart"
"$out/android_touch_smart"
