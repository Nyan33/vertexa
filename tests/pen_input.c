// Exercise the production Win32 -> stage -> builder -> document path with deterministic OS data.
// Only pointer queries, client origin and the downstream window proc are replaced. No tablet needed.
#include <windows.h>
#undef NDEBUG  // assertions stay enabled in Release builds
#include <assert.h>
#include <stdio.h>
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#undef MOD_SHIFT
#undef MOD_ALT
#undef MB_RIGHT

static POINTER_PEN_INFO input[64];
static UINT32 input_count;
static BOOL history_ok = TRUE;
static ULONG_PTR extra;
static int forwarded;
static BOOL test_type(UINT32 id, POINTER_INPUT_TYPE *type) { *type = PT_PEN; return TRUE; }
static BOOL test_history(UINT32 id, UINT32 *n, POINTER_PEN_INFO *p) {
    if (!history_ok) { *n = 0; return FALSE; }
    if (p) memcpy(p, input, sizeof(*p) * input_count);
    *n = input_count;
    return TRUE;
}
static BOOL test_info(UINT32 id, POINTER_PEN_INFO *p) { *p = input[0]; return TRUE; }
static BOOL test_origin(HWND hwnd, POINT *p) { p->x += 100; p->y += 50; return TRUE; }
static LPARAM test_extra(void) { return (LPARAM)extra; }
static LRESULT test_call(WNDPROC orig, HWND h, UINT m, WPARAM w, LPARAM l) { forwarded++; return 77; }
#define GetPointerType test_type
#define GetPointerPenInfoHistory test_history
#define GetPointerPenInfo test_info
#define ClientToScreen test_origin
#define GetMessageExtraInfo test_extra
#define CallWindowProcW test_call
#include "../src/platform/win32.c"
#undef GetPointerType
#undef GetPointerPenInfoHistory
#undef GetPointerPenInfo
#undef ClientToScreen
#undef GetMessageExtraInfo
#undef CallWindowProcW
#include "../src/app/stage.c"

App app;
Ui ui;
// These tests feed raw Win32 pointer messages, not render-time elapsed time.
uint64_t stm_now(void) { return 0; }
double stm_ms(uint64_t ticks) { return (double)ticks; }
static int commits;
bool app_modal(void) { return ui.modal || app.settings; }
void app_commit(void) { commits++; }
void app_play(bool on) { app.playing = on; }
bool app_tool_paints(char t) { return t == 'B' || t == 'Y' || t == 'E'; }
int texture_bitmap(const char *name) { return 0; }
int tipimg_bitmap(const char *name) { return 0; }
UiId ui_id(const char *s) { return 1; }   // stable stage identity; no UI layout needed in this harness

static void reset(char tool) {
    if (app.doc) doc_free(app.doc);
    memset(&app, 0, sizeof(app)); memset(&ui, 0, sizeof(ui));
    memset(&S, 0, sizeof(S)); memset(&W, 0, sizeof(W)); memset(&PF, 0, sizeof(PF));
    app.doc = doc_new(); app.tool = tool;
    app.brush_size = app.pencil_size = app.eraser_size = 10;
    app.fill = app.stroke = 0xff000000; app.alpha = app.brush_opacity = 100;
    app.curve = (Curve){2, {0, 1}, {0, 1}};
    app.brush_pressure = true;
    S.r = rect(10, 20, 500, 400); S.z = 2; S.ox = 30; S.oy = 40;
    W.scale = 2; plat_pen_handler(pen_input);
    input_count = 1; history_ok = TRUE; extra = 0; forwarded = commits = 0;
}
static LRESULT pointer(UINT message, UINT32 id, float x, float y, UINT flags, UINT penflags) {
    memset(input, 0, sizeof(input)); input_count = 1;
    input[0].pointerInfo.pointerId = id;
    input[0].pointerInfo.pointerFlags = flags;
    input[0].pointerInfo.ptPixelLocation = (POINT){(LONG)(100 + x * W.scale), (LONG)(50 + y * W.scale)};
    input[0].penMask = PEN_MASK_PRESSURE | PEN_MASK_TILT_X;
    input[0].pressure = 512; input[0].tiltX = 30; input[0].penFlags = penflags;
    return proc(NULL, message, MAKEWPARAM(id, flags), 0);
}
static int items(void) { Drawing *dr = st_drawing(false); return dr ? (int)arrlen(dr->items) : 0; }
static void down(void) {
    assert(pointer(WM_POINTERDOWN, 5, 120, 160, POINTER_FLAG_INCONTACT | POINTER_FLAG_INRANGE, 0) == 0);
    assert(S.drawing && S.pen_drawing && W.pen_id == 5);
    assert(arrlen(S.b.pts) == 1);  // ink already exists, before any promoted mouse event or frame
    assert(fabsf(S.b.pts[0].x - 40) < 0.01f && fabsf(S.b.pts[0].y - 50) < 0.01f);
    float expected_radius = app.tool == 'B' ? 2.5f : 5.0f;
    assert(fabsf(S.b.pts[0].r - expected_radius) < 0.01f); // brush pressure; fixed-width pencil/eraser
    feed_samples(); assert(S.drawing); // no mouse button is down
}
int main(void) {
    reset('B'); down();
    pointer(WM_POINTERUPDATE, 6, 200, 200, POINTER_FLAG_INCONTACT, 0);
    assert(W.pen_id == 5 && arrlen(S.b.pts) == 1); // another pointer cannot feed or end this stroke
    pointer(WM_POINTERUPDATE, 5, 600, 160, POINTER_FLAG_INCONTACT | POINTER_FLAG_INRANGE, 0);
    assert(arrlen(S.b.pts) > 1); // captured contact continues outside the stage
    pointer(WM_POINTERLEAVE, 5, 600, 160, POINTER_FLAG_INCONTACT | POINTER_FLAG_INRANGE, 0);
    assert(S.drawing); // leaving the window in range is not capture loss
    assert(pointer(WM_POINTERUP, 5, 600, 160, POINTER_FLAG_INRANGE, 0) == 0);
    assert(!S.drawing && !W.pen_id && items() == 1 && commits == 1);
    extra = 0xff515701u;
    assert(proc(NULL, WM_LBUTTONDOWN, 0, 0) == 0 && proc(NULL, WM_LBUTTONUP, 0, 0) == 0);
    assert(items() == 1 && commits == 1); // delayed promoted clicks cannot start a second stroke
    assert(proc(NULL, WM_RBUTTONDOWN, 0, 0) == 77); // a hovering barrel-button action still works
    extra = 0; assert(proc(NULL, WM_LBUTTONDOWN, 0, 0) == 77);
    extra = 0xff515781u; assert(proc(NULL, WM_LBUTTONDOWN, 0, 0) == 77); // touch is not pen
    puts("PASS: immediate ink, native pressure/transform, pointer ownership, outside drag, promotion, mouse");

    const char tools[] = {'B', 'Y', 'E'};
    for (int i = 0; i < 3; i++) {
        reset(tools[i]); down();
        pointer(WM_POINTERUP, 5, 120, 160, POINTER_FLAG_INRANGE, 0); // entire tap before a frame
        assert(items() == 1 && commits == 1 && !S.drawing && !ui.active);
        assert(st_drawing(false)->items[0].erase == (tools[i] == 'E'));
    }
    reset('B');
    pointer(WM_POINTERDOWN, 5, 120, 160, POINTER_FLAG_INCONTACT, PEN_FLAG_INVERTED);
    assert(S.draw_tool == 'E'); pointer(WM_POINTERUP, 5, 120, 160, 0, PEN_FLAG_INVERTED);
    assert(st_drawing(false)->items[0].erase);
    reset('B'); history_ok = FALSE; down();
    pointer(WM_POINTERUP, 5, 120, 160, 0, 0); assert(items() == 1);
    puts("PASS: short taps for brush/pencil/eraser, inverted pen, missing-history fallback");

    UINT cancels[] = {WM_POINTERCAPTURECHANGED, WM_KILLFOCUS, WM_ACTIVATEAPP, WM_POINTERLEAVE};
    for (int i = 0; i < 4; i++) {
        reset('B'); down();
        proc(NULL, cancels[i], cancels[i] == WM_ACTIVATEAPP ? 0 : 5, 0);
        assert(!S.drawing && !W.pen_id && !ui.active && items() == 1 && commits == 1);
        pointer(WM_POINTERUP, 5, 120, 160, 0, 0); assert(commits == 1);
    }
    reset('B'); down();
    pointer(WM_POINTERUPDATE, 5, 120, 160, POINTER_FLAG_CANCELED, 0);
    assert(!S.drawing && items() == 1);
    puts("PASS: capture/focus/activation/range loss and canceled pointer finish exactly once");

    for (int i = 0; i < 10; i++) {
        reset('B');
        switch (i) {
        case 0: app.home = true; break;
        case 1: ui.modal = true; break;
        case 2: ui.popup = 1; break;
        case 3: app.tool = 'V'; break;
        case 4: ui.in.key_down[SAPP_KEYCODE_SPACE] = true; break;
        case 5: doc_active(app.doc)->locked = true; break;
        case 6: S.pen_holes[S.npen_holes++] = rect(100, 100, 100, 100); break;
        case 7: ui.active = 123; break;
        case 8: S.r = rect(0, 0, 1, 1); break;
        case 9: input[0].penFlags = PEN_FLAG_BARREL; break;
        }
        assert(pointer(WM_POINTERDOWN, 5, 120, 160, POINTER_FLAG_INCONTACT, i == 9 ? PEN_FLAG_BARREL : 0) == 77);
        assert(!S.drawing && !W.pen_id && items() == 0);
        extra = 0xff515701u; assert(proc(NULL, WM_LBUTTONDOWN, 0, 0) == 77);
    }
    reset('B'); down(); pointer(WM_POINTERUP, 5, 120, 160, 0, 0);
    pointer(WM_POINTERDOWN, 5, 0, 0, POINTER_FLAG_INCONTACT, 0);
    extra = 0xff515701u; assert(proc(NULL, WM_LBUTTONDOWN, 0, 0) == 77); // next UI tap resets suppression
    puts("PASS: UI/modal/popup/other-tool/pan/locked-layer/control/barrel fallthrough and next UI tap");
    doc_free(app.doc);
    return 0;
}
