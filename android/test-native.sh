#!/usr/bin/env bash
# Portable check of the actual C model linked into the APK, independent of SDK.
set -euo pipefail
A=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
R=$(cd -- "$A/.." && pwd)
OUT="${OUT_DIR:-"$A/build"}/native"
mkdir -p "$OUT"
flags=()
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags=(-fsanitize=address,undefined -fno-omit-frame-pointer -no-pie)
fi
"${CC:-cc}" -std=gnu17 -O1 -g "${flags[@]}" -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$R/src" -I"$R/third_party" -I"$A/src/main/cpp" -DVX_ASSETS_DIR="\"$R/assets\"" \
    "$A/src/test/cpp/model_smoke.c" "$A/src/main/cpp/"{model,preview,platform}.c \
    "$R/src/doc/"{doc,io,bitmap,text,rig_demo}.c "$R/src/brush/brush.c" "$R/src/brush/smart_shape.c" "$R/src/assets.c" -lm \
    -o "$OUT/mobile-model"
"${CC:-cc}" -std=gnu17 -O1 -g "${flags[@]}" -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$R/src" -I"$R/third_party" "$R/tests/smart_shape.c" "$R/src/brush/"{smart_shape,brush}.c \
    "$R/src/doc/doc.c" -lm -o "$OUT/smart-shape"
(cd "$OUT"; ./mobile-model; ./smart-shape)
