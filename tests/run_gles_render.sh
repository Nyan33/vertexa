#!/usr/bin/env bash
# Linux GLES smoke test: e.g. Mesa EGL/GLES development headers and libraries.
# Optional EGL/GLES include flags and library paths: VX_GL_CFLAGS/VX_GL_LIBS.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${OUT_DIR:-build-gles}"
mkdir -p "$out"
read -r -a gl_cflags <<< "${VX_GL_CFLAGS:-}"
read -r -a gl_libs <<< "${VX_GL_LIBS:--lEGL -lGLESv2}"
"${CC:-cc}" -DEGL_NO_X11 -DSOKOL_GLES3 -std=gnu17 -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -DVX_ASSETS_DIR="\"$PWD/assets\"" -Isrc -Ithird_party "${gl_cflags[@]}" \
    tests/gles_render.c src/gfx/{render,font}.c src/render/scene.c src/assets.c src/platform/capture_gles.c \
    src/brush/brush.c src/brush/smart_shape.c src/geom/geom.c src/doc/{doc,bitmap}.c "${gl_libs[@]}" -lm -o "$out/gles_render"
EGL_PLATFORM="${EGL_PLATFORM:-surfaceless}" "$out/gles_render"
