# Native pen stroke input

Brush (B), pencil (Y) and eraser (E) strokes on an editable stage now start in the
window-thread `WM_POINTERDOWN` handler. They use the existing coordinate fit,
pressure/tilt, stage transform, brush builder and document commit path. They do
not wait for Windows to promote a contact to a mouse click.

The stage claims only painting contacts that start in its drawing area. Stage
controls, breadcrumbs, panels, popups, modal windows, non-paint tools, Space-pan
and barrel-button contacts keep their normal mouse path. Windows implicitly
captures a pointer to the HWND that received DOWN. Only that pointer ID can feed
or finish its native stroke. UP commits it; capture loss, focus loss, application
deactivation, cancellation or loss of range commits the points already received
exactly once. Leaving the stage/window while still captured and in range keeps
the stroke alive. Document/frame shortcuts and autosave wait until the native
painting contact ends, so a stroke cannot be committed into a different tab or frame.

Claimed pointer messages are consumed. A signature check also rejects delayed
promoted pen primary-button messages for that contact; genuine mouse and touch messages
are not rejected. The next unclaimed pen DOWN restores promotion for UI clicks.

## Automated Windows regression

Use the same MSYS2 UCRT64 GCC environment as the application:

```sh
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release -DVX_INPUT_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The Windows CI workflow runs this test before packaging.

`tests/pen_input.c` calls the production window procedure, pen sample conversion,
stage handler, builder and document code. Only Windows pointer queries, client
origin and the downstream window procedure are replaced with deterministic data.
It asserts that ink exists before any promoted mouse message or render frame,
checks logical/document coordinates and pressure, a complete tap between frames,
all three paint tools, the inverted eraser, unrelated pointer IDs, capture/focus/
range loss, late promoted clicks, genuine mouse/touch forwarding, UI fallthrough
and drivers without sample history. This does not test a device driver, Windows'
actual pointer capture/promotion, rendering or physical latency.

A portable stage regression can also run on Linux, without Wine or a GPU:

```sh
mkdir -p build-tests
gcc -std=c17 -O1 -g -flto -fwhole-program -ffunction-sections -fdata-sections \
  -fsanitize=address,undefined -Isrc -Ithird_party tests/pen_stage.c \
  src/brush/brush.c src/doc/doc.c -Wl,--gc-sections -lm -o build-tests/pen_stage_test
./build-tests/pen_stage_test
```

This runs the production stage handler, builder and document commits. It covers
immediate ink, native pressure and transforms, taps, mouse-sample isolation,
ownership gates, cancellation and independent mouse input. It does not execute
the Win32 window procedure; use the Windows test above for that layer.

## Manual Windows check with a real tablet

1. Build the baseline and this branch with identical settings. Launch each with
   `vertexa.exe --pen-log`, create a document and select an unlocked vector layer.
   Record the Windows version, tablet/driver version, Windows Ink setting, monitor
   mapping, display DPI and Vertexa interface scale.
2. With B selected, touch down and hold still, then make a very slow short stroke.
   Ink should appear at contact on the next render frame, before any movement
   threshold or delayed mouse click. Repeat several times at different locations.
   Compare baseline and branch using screen recording or slow-motion video; no
   numeric latency improvement is asserted by the deterministic tests.
3. Make very quick taps (shorter than a frame), several separate taps, fast curves
   and pressure/tilt changes. Repeat with Y and E. Check that each tap creates one
   dot/erase mark and one Undo removes exactly one stroke. Verify the eraser end
   and the “eraser end uses selected tool” preference.
4. Start a stroke on the stage, drag across a panel and beyond the window, then
   release. It must remain one stroke, finish on release and leave no stuck ink.
   Repeat while Alt-Tabbing away, minimizing, or otherwise losing pointer capture.
   Return and draw again; each interrupted stroke should have finished once.
5. Tap toolbar buttons, colors, timeline, menus, zoom/camera controls and symbol
   breadcrumbs. Test popup dismissal, Settings, a locked/hidden layer, selection
   and shape tools, Space-pan and the barrel button. Those contacts must keep
   their existing UI behavior and must not create paint strokes.
6. Immediately after drawing, use the real mouse to click controls and draw.
   Repeat with the pen hovering nearby, and repeat pen-to-mouse-to-pen switches.
   Check for missing mouse clicks, duplicate strokes and spurious UI activation
   when a pen is released. If available, repeat with a touchscreen.
7. Repeat the position/pressure tests at 100%, 150% and 200% display DPI, with
   different tablet mappings, stage zoom/pan, interface scale, camera view and
   edit-in-place symbols. Coordinates and stroke width should stay aligned.

The log is `%APPDATA%/Vertexa/pen-log.txt`. A claimed contact records
`native DOWN claimed` and the stage records `stage native DOWN` with its drawing
coordinates before the corresponding `native UP`. Save the log with the device
configuration and video when reporting a failure.
