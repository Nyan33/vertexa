// Gesture UI for the Cutter; the section helpers are also used by Selection.
#include "app/app.h"
#include "geom/cutter.h"
#include "geom/geom.h"
#include "render/scene.h"
#include "sokol/sokol_app.h"

static float path_step(void) { return MAX(0.4f, 1.5f * st_unit()); }

static void add_cut(float **cuts, float s) { arrput(*cuts, s); }

static int cmp_float(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }

// all places where the centerline of `self` is crossed: by other strokes and by itself
static float *collect_cuts(const Path *P, const Item *self, bool all_layers) {
    float *cuts = NULL;
    int n = (int)arrlen(P->p);
    // itself (non-adjacent segments)
    for (int i = 0; i + 1 < n; i++) {
        V2 a = v2(P->p[i].x, P->p[i].y), b = v2(P->p[i + 1].x, P->p[i + 1].y);
        for (int j = i + 2; j + 1 < n; j++) {
            if (self->flags & ITF_CLOSED && i == 0 && j == n - 2) continue;
            V2 c = v2(P->p[j].x, P->p[j].y), dd = v2(P->p[j + 1].x, P->p[j + 1].y);
            if (MAX(a.x, b.x) < MIN(c.x, dd.x) || MAX(c.x, dd.x) < MIN(a.x, b.x) || MAX(a.y, b.y) < MIN(c.y, dd.y) || MAX(c.y, dd.y) < MIN(a.y, b.y)) continue;
            float t, u;
            if (seg_isect(a, b, c, dd, &t, &u)) {
                add_cut(&cuts, P->s[i] + (P->s[i + 1] - P->s[i]) * t);
                add_cut(&cuts, P->s[j] + (P->s[j + 1] - P->s[j]) * u);
            }
        }
    }
    // other strokes: the active drawing, or every visible drawing at this frame
    Doc *d = app.doc;
    Timeline *tl = doc_tl(d);
    Drawing *mine = st_drawing(false);
    for (ptrdiff_t li = 0; li < arrlen(tl->layers); li++) {
        Layer *l = &tl->layers[li];
        Drawing *dr = doc_drawing_at(d, l, tl->frame);
        if (!dr || (!all_layers && dr != mine) || doc_hidden(d, l)) continue;
        for (ptrdiff_t k = 0; k < arrlen(dr->items); k++) {
            Item *o = &dr->items[k];
            if (o == self || o->kind != IT_STROKE || o->erase) continue;
            if (o->bx1 < self->bx0 || o->bx0 > self->bx1 || o->by1 < self->by0 || o->by0 > self->by1) continue;
            Path Q = path_of(o, path_step());
            int m = (int)arrlen(Q.p);
            for (int i = 0; i + 1 < n; i++) {
                V2 a = v2(P->p[i].x, P->p[i].y), b = v2(P->p[i + 1].x, P->p[i + 1].y);
                float x0 = MIN(a.x, b.x), x1 = MAX(a.x, b.x), y0 = MIN(a.y, b.y), y1 = MAX(a.y, b.y);
                if (x1 < o->bx0 || x0 > o->bx1 || y1 < o->by0 || y0 > o->by1) continue;
                for (int j = 0; j + 1 < m; j++) {
                    V2 c = v2(Q.p[j].x, Q.p[j].y), dd = v2(Q.p[j + 1].x, Q.p[j + 1].y);
                    if (x1 < MIN(c.x, dd.x) || MAX(c.x, dd.x) < x0 || y1 < MIN(c.y, dd.y) || MAX(c.y, dd.y) < y0) continue;
                    float t;
                    if (seg_isect(a, b, c, dd, &t, NULL)) add_cut(&cuts, P->s[i] + (P->s[i + 1] - P->s[i]) * t);
                }
            }
            path_free(&Q);
        }
    }
    if (arrlen(cuts)) qsort(cuts, arrlen(cuts), sizeof(float), cmp_float);
    return cuts;
}

// the piece around arc length u: between the nearest cuts on either side
static void range_around(const Path *P, const float *cuts, bool closed, float u, float *a, float *b) {
    int n = (int)arrlen(cuts);
    float eps = 0.01f;
    *a = closed && n ? cuts[n - 1] - P->len : 0;   // wraps around for closed strokes
    *b = closed && n ? cuts[0] + P->len : P->len;
    for (int i = 0; i < n; i++) {
        if (cuts[i] < u - eps) *a = cuts[i];
        else if (cuts[i] > u + eps) { *b = cuts[i]; break; }
    }
}

// dense points of the path between arc lengths s0 and s1
static void piece_points(const Path *P, float s0, float s1, SPt **out) {
    arrput(*out, path_at(P, s0));
    for (ptrdiff_t i = 0; i < arrlen(P->p); i++) if (P->s[i] > s0 && P->s[i] < s1) arrput(*out, P->p[i]);
    arrput(*out, path_at(P, s1));
}

static struct {
    Doc *doc;
    Timeline *timeline;
    int frame, layer;
    u32 version;
    bool all;
    V2 *points;
} G;

void trim_cancel(void) {
    G.doc = NULL;
    arrsetlen(G.points, 0);
}

static void sample(V2 p, float threshold) {
    if (!arrlen(G.points) || hypotf(p.x - arrlast(G.points).x, p.y - arrlast(G.points).y) >= threshold) {
        if (arrlen(G.points) < 4096) arrput(G.points, p);
        else arrlast(G.points) = p;
    }
}

void trim_tool(UiResp *re) {
    Doc *d = app.doc;
    Timeline *tl = doc_tl(d);
    if (G.doc && (G.doc != d || G.timeline != tl || G.frame != tl->frame ||
                  G.layer != tl->active || G.version != d->version || ui.in.key_pressed[SAPP_KEYCODE_ESCAPE])) trim_cancel();
    if (re->hover || G.doc) ui_cursor(SAPP_MOUSECURSOR_CROSSHAIR);
    if (re->pressed) {
        trim_cancel();
        G.all = app.trim_all_layers || (ui.in.mods & MOD_CTRL);
        const char *why = G.all ? NULL : st_cannot_edit();
        if (why) { app_toast("%s", why); return; }
        if (app.playing) app_play(false);
        G.doc = d; G.timeline = tl; G.frame = tl->frame; G.layer = tl->active; G.version = d->version;
        sample(st_local(ui.press_pos), 0);
    }
    if (!G.doc) return;
    if (re->held || re->released) {
        int start = re->pressed ? (ui.left_press_event ? ui.left_press_sample : ui.nmsamples) : 0;
        int stop = re->released && ui.left_release_event ? ui.left_release_sample : ui.nmsamples;
        for (int i = start; i < stop; i++) sample(st_local(ui.msamples[i]), 0.4f * st_unit());
        V2 end = re->released && ui.left_release_event ? ui.left_release_pos : ui.in.mouse;
        sample(st_local(end), 0.15f * st_unit());
    }
    if (re->released) {
        if (arrlen(G.points) >= 2 && cutter_sweep(d, G.points, (int)arrlen(G.points), app.trim_mode, G.all)) select_clear();
        trim_cancel();
    } else if (!re->held) trim_cancel();
}

void trim_overlay(void) {
    if (G.doc != app.doc || !arrlen(G.points)) return;
    V2 end = st_screen(arrlast(G.points));
    for (int i = 0; i + 1 < arrlen(G.points); i++) {
        V2 a = st_screen(G.points[i]), b = st_screen(G.points[i + 1]);
        dl_line(ui.dl, a, b, 3.5f, col_a(C_BG, 0xe0));
        dl_line(ui.dl, a, b, 1.5f, C_AC);
    }
    dl_circle(ui.dl, end, 2.5f, C_AC);
}

/* ── shared with the Selection tool: sections of strokes between their intersections ── */

float cut_step(void) { return path_step(); }

bool stroke_section_at(const Path *P, const Item *it, V2 p, float *a, float *b) {
    bool closed = (it->flags & ITF_CLOSED) != 0;
    float u = path_project(P, p, NULL);
    float *cuts = collect_cuts(P, it, false);
    range_around(P, cuts, closed, u, a, b);
    bool part = arrlen(cuts) > 0 && *b - *a < P->len - 1e-3f;
    arrfree(cuts);
    return part;
}

Item stroke_piece(const Path *P, const Item *it, float a, float b) {
    float L = P->len;
    if (L <= 0) return item_copy(it);
    float shift = floorf(a / L) * L;   // closed strokes: ranges may wrap past the start
    a -= shift; b -= shift;
    SPt *pts = NULL;
    if (b <= L + 1e-4f) piece_points(P, a, MIN(b, L), &pts);
    else {
        piece_points(P, a, L, &pts);
        SPt *tail = NULL;
        piece_points(P, 0, MIN(b - L, L), &tail);
        for (ptrdiff_t i = 1; i < arrlen(tail); i++) arrput(pts, tail[i]);
        arrfree(tail);
    }
    Item o = stroke_from_dense(pts, (int)arrlen(pts), it, 0.12f * st_unit());
    arrfree(pts);
    return o;
}
