#undef NDEBUG
#include <assert.h>

#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#include "app/app.h"

App app;
Ui ui;
static int clears;
V2 st_local(V2 p) { return p; }
float st_unit(void) { return 1; }
const char *st_cannot_edit(void) { return NULL; }
void app_play(bool on) { app.playing = on; }
void app_toast(const char *fmt, ...) { (void)fmt; }
void ui_cursor(int cursor) { (void)cursor; }
void select_clear(void) { clears++; }

static Drawing *active(Doc *d) { return doc_drawing_at(d, doc_active(d), doc_tl(d)->frame); }

static void line(Drawing *dr, Color c, const V2 *p, int n, bool closed) {
    Item it = {.kind = IT_STROKE, .flags = ITF_LINEAR | (closed ? ITF_CLOSED : 0),
        .color = c, .tip = TIP_ROUND, .aspect = 1};
    for (int i = 0; i < n; i++) arrput(it.pts, ((SPt){p[i].x, p[i].y, 2}));
    item_bounds(&it);
    arrput(dr->items, it);
}

static void pair(Drawing *dr, Color c, float x, float y, float x2, float y2) {
    line(dr, c, (V2[]){{x,y},{x2,y2}}, 2, false);
}

static void expect_endpoints(const Item *it, float x0, float x1) {
    assert(fabsf(it->pts[0].x - x0) < .02f);
    assert(fabsf(arrlast(it->pts).x - x1) < .02f);
}

static void tails(void) {
    Doc *d = doc_new();
    Drawing *dr = active(d);
    const Color red = hex(0xff0000), green = hex(0x00ff00);
    pair(dr, red, 0, 0, 100, 0);
    pair(dr, red, 0, 10, 100, 10);
    pair(dr, green, 30, -15, 30, 25);
    pair(dr, green, 70, -15, 70, 25);
    assert(!cutter_sweep(d, (V2[]){{10,-5},{10,-5}}, 2, TRIM_MULTIPLE, false));
    assert(!hist_undo(d)); // a click didn't create a phantom undo state
    assert(cutter_sweep(d, (V2[]){{10,-10},{10,30},{90,30},{90,-10}}, 4, TRIM_MULTIPLE, false) == 2);
    assert(arrlen(dr->items) == 4);
    expect_endpoints(&dr->items[0], 30, 70);
    expect_endpoints(&dr->items[1], 30, 70);
    d = hist_undo(d);
    assert(d && !hist_undo(d));
    expect_endpoints(&active(d)->items[0], 0, 100);
    Doc *redo = hist_redo(d);
    assert(redo);
    expect_endpoints(&active(redo)->items[1], 30, 70);
    doc_free(redo);
    hist_clear();
}

static void mode_and_boundaries(void) {
    Doc *d = doc_new();
    Drawing *dr = active(d);
    pair(dr, hex(0), 0, 0, 100, 0);
    V2 swipe[] = {{10,-20},{10,20}};
    assert(!cutter_sweep(d, swipe, 2, TRIM_MULTIPLE, false));
    assert(arrlen(dr->items) == 1 && !hist_undo(d));
    pair(dr, hex(1), 30, -15, 30, 25);
    pair(dr, hex(2), 0, 10, 100, 10);
    assert(cutter_sweep(d, swipe, 2, TRIM_SINGLE, false) == 1);
    expect_endpoints(&dr->items[0], 30, 100);
    expect_endpoints(&dr->items[2], 0, 100);
    assert(cutter_sweep(d, swipe, 2, TRIM_WHOLE, false) == 1);
    assert(arrlen(dr->items) == 2);
    doc_free(d); hist_clear();
}

static void closed_and_layers(void) {
    Doc *d = doc_new();
    int orig = d->scene.active;
    Drawing *dr = active(d);
    line(dr, hex(0), (V2[]){{0,0},{100,0},{100,40},{0,40}}, 4, true);
    Layer *other = doc_add_layer(d, LT_VECTOR, "Locked guides");
    int id = other->id;
    Drawing *guide = doc_drawing_at(d, other, 1);
    other->locked = true;
    pair(guide, hex(1), 40, -10, 40, 50);
    d->scene.active = orig;
    V2 swipe[] = {{80,-10},{80,10}};
    assert(!cutter_sweep(d, swipe, 2, TRIM_MULTIPLE, false));
    assert(cutter_sweep(d, swipe, 2, TRIM_MULTIPLE, true) == 1);
    dr = active(d);
    assert(arrlen(dr->items) == 1 && !(dr->items[0].flags & ITF_CLOSED));
    expect_endpoints(&dr->items[0], 40, 40);
    assert(doc_layer(d, id)->locked && arrlen(guide->items) == 1);
    doc_free(d); hist_clear();
}

static void immutable_crossing(void) {
    Doc *d = doc_new();
    Drawing *dr = active(d);
    pair(dr, hex(0x0000ff), 0, 0, 100, 0);
    pair(dr, hex(0xff0000), 30, -25, 30, 20);
    // Hit the horizontal tail and the vertical top in one gesture. Both need the
    // original intersection even though either neighboring stroke will be changed.
    V2 p[] = {{10,10},{10,-10},{50,-10}};
    assert(cutter_sweep(d, p, 3, TRIM_MULTIPLE, false) == 2);
    expect_endpoints(&dr->items[0], 30, 100);
    assert(fabsf(dr->items[1].pts[0].y) < .02f);
    doc_free(d); hist_clear();
}
static void gesture_input(void) {
    Doc *d = app.doc = doc_new();
    Drawing *dr = active(d);
    pair(dr, hex(0), 0, 0, 100, 0);
    pair(dr, hex(1), 30, -15, 30, 25);
    // Moves before the press / after release must not count. A fast sweep can
    // have press and release in the very same UI frame.
    ui.press_pos = v2(10, -5);
    ui.in.mouse = v2(90, -20);
    ui.left_press_event = ui.left_release_event = true;
    ui.left_press_sample = 1; ui.left_release_sample = 2;
    ui.left_release_pos = v2(10, 5);
    ui.msamples[0] = v2(90, 20); ui.msamples[1] = v2(10, 0); ui.msamples[2] = v2(90, 20);
    ui.nmsamples = 3;
    trim_tool(&(UiResp){.pressed = true, .released = true});
    assert(clears == 1 && arrlen(dr->items) == 2);
    expect_endpoints(&dr->items[0], 30, 100);
    Doc *prev = hist_undo(d);
    assert(prev && !hist_undo(prev));
    doc_free(prev);
    hist_clear();
    app.doc = NULL;
}

int main(void) {
    tails();
    mode_and_boundaries();
    closed_and_layers();
    immutable_crossing();
    gesture_input();
    puts("PASS: cutter sweep, first contact, closed path, protected layers, stable crossings and undo");
    return 0;
}
