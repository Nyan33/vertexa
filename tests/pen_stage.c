// Portable regression of the production stage handler, builder and document commit path.
// Windows-specific routing and promotion are covered separately in pen_input.c.
#undef NDEBUG  // assertions stay enabled in Release builds
#include <assert.h>
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#include "../src/app/stage.c"

App app;
Ui ui;
static int commits;
static PenHandler handler;
void plat_pen_handler(PenHandler fn) { handler = fn; }
bool plat_pen_logging(void) { return false; }
void plat_pen_log(const char *fmt, ...) {}
bool app_modal(void) { return ui.modal || app.settings; }
void app_commit(void) { commits++; }
void app_play(bool on) { app.playing = on; }
bool app_tool_paints(char t) { return t == 'B' || t == 'Y' || t == 'E'; }
int texture_bitmap(const char *name) { return 0; }
int tipimg_bitmap(const char *name) { return 0; }
UiId ui_id(const char *s) { return 1; }

static void reset(char tool) {
    if (app.doc) doc_free(app.doc);
    memset(&app, 0, sizeof(app)); memset(&ui, 0, sizeof(ui)); memset(&S, 0, sizeof(S));
    app.doc = doc_new(); app.tool = tool;
    app.brush_size = app.pencil_size = app.eraser_size = 10;
    app.fill = app.stroke = 0xff000000; app.alpha = app.brush_opacity = 100;
    app.curve = (Curve){2, {0, 1}, {0, 1}}; app.brush_pressure = true;
    S.r = rect(10, 20, 500, 400); S.z = 2; S.ox = 30; S.oy = 40;
    plat_pen_handler(pen_input); commits = 0;
}
static int items(void) { Drawing *dr = st_drawing(false); return dr ? (int)arrlen(dr->items) : 0; }
int main(void) {
    PenSample p = {.x = 120, .y = 160, .pressure = 0.5f, .tilt = 30};
    reset('B');
    assert(handler(PEN_DOWN, &p));
    assert(S.drawing && S.pen_drawing && arrlen(S.b.pts) == 1 && !ui.in.down[MB_LEFT]);
    assert(fabsf(S.b.pts[0].x - 40) < 0.01f && fabsf(S.b.pts[0].y - 50) < 0.01f);
    assert(fabsf(S.b.pts[0].r - 2.5f) < 0.01f);
    ui.msamples[ui.nmsamples++] = v2(450, 350);
    feed_samples(); assert(arrlen(S.b.pts) == 1); // promoted mouse cannot feed native ink
    PenSample outside = p; outside.x = 600;
    assert(handler(PEN_MOVE, &outside) && arrlen(S.b.pts) > 1);
    assert(handler(PEN_UP, NULL) && items() == 1 && commits == 1 && !S.drawing && !ui.active);
    assert(!handler(PEN_UP, NULL) && commits == 1);
    puts("PASS: ink before mouse/frame, pressure and transform, outside movement, mouse isolation, one commit");
    const char tools[] = {'B', 'Y', 'E'};
    for (int i = 0; i < 3; i++) {
        reset(tools[i]); assert(handler(PEN_DOWN, &p)); assert(handler(PEN_UP, NULL));
        assert(items() == 1 && commits == 1 && st_drawing(false)->items[0].erase == (tools[i] == 'E'));
    }
    reset('B'); p.eraser = true; assert(handler(PEN_DOWN, &p));
    assert(S.draw_tool == 'E'); assert(handler(PEN_UP, NULL)); assert(st_drawing(false)->items[0].erase);
    reset('B'); app.pen_eraser_tool = true; assert(handler(PEN_DOWN, &p));
    assert(S.draw_tool == 'B'); assert(handler(PEN_CANCEL, NULL)); assert(items() == 1 && !ui.active);
    p.eraser = false;
    puts("PASS: short taps for all paint tools, eraser end/preference, cancellation");
    for (int i = 0; i < 9; i++) {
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
        }
        assert(!handler(PEN_DOWN, &p) && !S.drawing && items() == 0);
    }
    reset('B'); app.playing = true; assert(handler(PEN_DOWN, &p)); assert(!app.playing);
    assert(handler(PEN_CANCEL, NULL));
    puts("PASS: stage/control/modal/popup/pan/tool/layer ownership gates and playback stop");
    reset('B');
    bb_begin(&S.b, opts_for('B')); S.drawing = true;
    ui.msamples[ui.nmsamples++] = v2(120, 160); feed_samples();
    assert(arrlen(S.b.pts) == 1 && fabsf(S.b.pts[0].r - 5) < 0.01f);
    finish_stroke(); assert(items() == 1);
    puts("PASS: independent real-mouse feed retains full pressure");
    doc_free(app.doc);
    return 0;
}
