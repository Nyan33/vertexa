#!/usr/bin/env bash
# Host Linux EGL/GLES: exercise the native C editor with phone/tablet layouts.
# Android OS events, dialogs and audio output are not part of this test.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${OUT_DIR:-build-gles}"
mkdir -p "$out"
read -r -a gl_cflags <<< "${VX_GL_CFLAGS:-}"
read -r -a gl_libs <<< "${VX_GL_LIBS:--lEGL -lGLESv2}"
"${CC:-cc}" -D__ANDROID__ -DEGL_NO_X11 -DSOKOL_GLES3 -std=gnu17 -O1 -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -D_stricmp=strcasecmp -D_strnicmp=strncasecmp -DVX_ASSETS_DIR="\"$PWD/assets\"" -Isrc -Ithird_party "${gl_cflags[@]}" \
    tests/android_workspace.c src/app/*.c src/gfx/{render,font,logo}.c src/render/scene.c src/assets.c \
    src/brush/brush.c src/brush/smart_shape.c src/geom/*.c src/doc/*.c src/platform/capture_gles.c src/ui/ui.c src/audio/audio.c \
    "${gl_libs[@]}" -pthread -lm -o "$out/android_workspace"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
EGL_PLATFORM="${EGL_PLATFORM:-surfaceless}" "$out/android_workspace" "$tmp"
