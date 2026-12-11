# Vertexa Mobile • Android prototype

A native Android sketch/flipbook workspace, not a WebView. The phone UI uses Android
Views and Canvas; JNI shares the desktop document, brush builder, history, frame
picker, bone/IK evaluator, Warp math, and VXA read/write. Use a copy of your existing
projects while testing this preview.

## Try it

- **Phone, portrait:** tap **Draw** or **Erase** in the short dock just above the frame
  strip. Use **+ Frame** to append a blank key or copy the active drawing. Tap numbered
  frames to scrub. **Layers** beside the timeline selects, hides or locks a layer, or
  adds a drawing layer. The bottom-right chevron collapses the strip.
- **Landscape:** the same tools move to a slim dock on the right. Timeline remains
  below the stage. **Library** is an independent panel on the right. On the phone it
  is a sheet at the bottom, not a layer menu.
- Tap **Draw ▾** while drawing to open **Brushes**. From Erase, the first tap
  returns to the last brush; tap again to browse. Sketch, Ink and Markers have
  live stroke samples drawn by the same native BrushBuilder and Canvas code as the
  stage. The last choice survives a restart. **Ink** still changes color/size;
  picking a brush does not reset them. These are built-in vector tips (no SUT,
  stamp or texture import on mobile).
- **File → Smart Shape** is off by default. While using Draw, sketch a straight
  line or a closed oval, triangle or four-sided shape, then hold your finger or pen
  still. The preview snaps after a short pause; lift to commit one undoable stroke.
  Keep moving to go back to freehand. Ambiguous shapes, open arcs and the eraser
  stay unchanged. This is the draw-and-hold interaction, not an Edit Shape menu.
- **Fit** restores the camera. Two fingers
  pan/zoom without committing a mark. **Pen only** uses a finger for navigation
  instead of ink, while a stylus and its eraser tip work normally.
- On contact, Android forwards the initial point and batched MotionEvent
  coordinates/pressure directly to the shared brush. Range-normalized pressure changes
  stroke width. Fingers and styluses without usable pressure use full width; an
  advertised pressure range uses a nonzero minimum size. Hover and canceled palm
  contacts never commit marks.
- **File → Open Mika rig demo** demonstrates existing rig/IK and vector Warp preview.
  Scrub from frame 24 to 35 for the pinned wrist. Select an animated Graphic layer
  (for example **Eyes - Graphic symbol**) and open **Library → Frame Picker**. A drawing
  choice is keyed at the active frame; previous frames stay as they were.
- **Library → Import image** imports a local PNG/JPEG. Tap a library image or Graphic
  to place it at the center of the stage on the active drawing layer. **File** opens
  and saves .vxa copies through Android's file picker. An internal local autosave
  survives restart; no account or network permission is needed.

This is not a full Android port. The preview has no bone or Warp authoring, no
sound transport, and no FLA/SUT import. Embedded VXA audio is kept for desktop
playback. Vector Warp preview is approximate; masks, bitmap warping, gradients,
shape tweens, image-tip brushes, blend/filter effects, camera and editable text
do not have desktop parity (existing data stays in the document). Ink on a
Warp layer is intentionally blocked to avoid writing in the wrong coordinate space.
The eraser shows a cursor during a drag and applies when lifted.

## Build and install

Linux x86_64 build host with a JDK (21 tested), `zip`, Android SDK Platform 35,
Build Tools 35.0.0, NDK r27c (27.2.12479018) and Android platform tools for ADB:

```bash
export ANDROID_HOME="$HOME/Android/Sdk"
sdkmanager "platforms;android-35" "build-tools;35.0.0" "ndk;27.2.12479018" platform-tools
./android/build-apk.sh
adb install -r android/build/Vertexa-Mobile.apk
adb shell am start -n com.vertexa.mobile/.MainActivity
```

The prototype targets API 34, requires Android 8 (API 26) or newer, and ships
arm64-v8a and x86_64. The script makes its own local signing key on first build;
keep it to install later builds over this one. `VERTEXA_KEYSTORE`,
`VERTEXA_KEY_ALIAS`, `VERTEXA_STORE_PASS` and `VERTEXA_KEY_PASS` override defaults.
APK output, work files and keys are ignored by Git.

To exercise the production MotionEvent/Canvas handlers and native bridge on an
Android device or emulator (synthetic stylus events, not a hardware pressure test):

```bash
./android/build-smoke-apk.sh
adb install -r android/build/Vertexa-Mobile-Smoke.apk
adb shell am instrument -w com.vertexa.mobile.testing/com.vertexa.mobile.MobileSmoke
```
