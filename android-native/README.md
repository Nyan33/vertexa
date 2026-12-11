# Vertexa Native Android preview

This target runs Vertexa's C editor in a NativeActivity with OpenGL ES 3.0.
The UI uses the shared Home, stage, timeline, brushes, palettes and document
model with touch layouts for phones and tablets. Java handles the Android
document picker, not drawing.

The APK installs as **Vertexa** (`com.vertexa.mobile.nativeport`, Android 8.0+
on arm64-v8a or x86_64). It can sit alongside the earlier Java prototype in
`android/`. They have separate app storage; projects are not migrated.

## First project

- **Home:** tap the size row for a preset or **Custom**. On the keypad,
  select W, H or fps, enter the value, then tap **Done**. Tap **New animation**
  (**New** on compact screens). Tap a card in **Recent** to reopen a local file.
- **Open** uses Android's document picker for a `.vxa`. Vertexa edits a private
  working copy, not the source file. The **disk** saves locally. The **up arrow
  in a tray** writes a separate `.vxa` copy through the picker; exporting does
  not mark local changes as saved. Export important work before uninstalling
  or clearing app data.
- The **top-left arrow** closes the project, asking about unsaved changes.
  The two curved arrows undo and redo. **Sliders** open Properties, and the
  **folder** at the top right opens the project Library (symbols and images).
  The **gear** on Home or in the editor opens app-wide **Settings**. Use
  **Previous** and **Next** to page through settings on a small screen.
  Changes persist on this device. Under **Theme**, tap **New theme** to copy
  the active colors or use the pencil to edit a saved custom theme. Pick a
  UI color, adjust it with the original color wheel, then tap **Done** and
  **Save**. **Reset color** restores that color to its value before editing.
  Saved themes are available alongside the built-in presets. The drawing
  palette is separate.
- The tool dock sits above the timeline on portrait phones and on the right
  in landscape or on a tablet. Tap the active **brush** for presets, or the
  **six dots** for more tools. Tap the **color circle** at the end of the phone
  dock or beside Library on tablets for Fill/Stroke, the color wheel, opacity
  and swatches. Use the check mark or tap outside a panel to dismiss it.
- **Stage:** draw with one finger or a stylus. Quick two-finger tap undoes an
  edit; move two fingers to pan or pinch to zoom. Brush Pressure and Tilt
  controls are in Properties. Actual pressure, tilt and eraser support depend
  on the device and pen. In **Settings → General → Smart Shape**, choose
  **Draw and hold**. Draw a line, arc, ellipse, triangle, or quadrilateral,
  then pause for about half a second. If Smart Shape recognizes the stroke,
  drag without lifting: scale and rotate a closed shape, move the loose end
  of a line, or extend and shorten an arc. Lift to commit one undoable stroke.
  Any ambiguous trace stays freehand. Smart Shape is off by default and
  does not change how the eraser works.
- **Timeline:** the stack button expands or collapses the layer/frame grid.
  Short landscape windows start with playback controls only. **+** adds a
  vector layer. Select a layer and tap the **trash** beside **+** to delete
  it. The last layer stays, and deleting a folder keeps its child layers.
  **Undo** restores the whole deletion. Use previous/play/next for transport, the filmstrip for
  frames, keys and tweens, and overlapping squares for onion skinning.

This is a preview, not full desktop parity. There is no Android text keyboard
bridge, Flash/Clip Studio import or spritesheet export. Some desktop controls
still assume mouse or keyboard input. AAudio playback, physical pen behavior
and suspend recovery need device testing. Work on copies.

## Build

Install the Android 35 platform, build tools 35.0.0, NDK r27c, CMake, Ninja,
a JDK and zip. Set `ANDROID_HOME` (or `ANDROID_SDK_ROOT`) and run from the
repository root:

```sh
./android-native/build-apk.sh
adb install -r android-native/build/Vertexa-Native.apk
```

`ANDROID_NDK_HOME`, `PLATFORM_JAR` and `ANDROID_BUILD_TOOLS` override tool
paths. Keep the same signing key for in-place updates; by default the script
generates a local preview key in `android-native/build/prototype.jks`.
