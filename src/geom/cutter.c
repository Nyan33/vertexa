#include "geom/cutter.h"
#include "geom/geom.h"

// Keep cut tolerances in document units, independent of the canvas zoom.
#define CUT_EPS 0.015f
#define CUT_STEP 0.75f

typedef struct { float x0, y0, x1, y1; } Box;
typedef struct { float a, b; } Range;
typedef struct { Drawing *drawing; int index; bool target, closed; Box box; Path path; Range *remove; } Line;
typedef struct { float time; int line; Range interval; } Hit;

static V2 xy(SPt p) { return v2(p.x, p.y); }
static Box bounds(V2 a, V2 b) { return (Box){MIN(a.x,b.x), MIN(a.y,b.y), MAX(a.x,b.x), MAX(a.y,b.y)}; }
static bool overlaps(Box a, Box b) { return a.x0 <= b.x1 && a.x1 >= b.x0 && a.y0 <= b.y1 && a.y1 >= b.y0; }
static void include(Box *b, V2 p) {
    b->x0 = MIN(b->x0, p.x); b->x1 = MAX(b->x1, p.x);
    b->y0 = MIN(b->y0, p.y); b->y1 = MAX(b->y1, p.y);
}

static Path cut_path(const Item *it) {
    if (!(it->flags & ITF_LINEAR)) return path_of(it, CUT_STEP);
    Path p = {0};
    for (int i = 0; i < arrlen(it->pts); i++) arrput(p.p, it->pts[i]);
    if ((it->flags & ITF_CLOSED) && arrlen(p.p) > 2) { SPt first = p.p[0]; arrput(p.p, first); }
    for (int i = 0; i < arrlen(p.p); i++) {
        if (i) p.len += hypotf(p.p[i].x - p.p[i - 1].x, p.p[i].y - p.p[i - 1].y);
        arrput(p.s, p.len);
    }
    return p;
}

static float along(const Path *p, int segment, float fraction) {
    return lerpf(p->s[segment], p->s[segment + 1], fraction);
}

static bool cross(const Path *a, int i, const Path *b, int j, float *t, float *u) {
    V2 x = xy(a->p[i]), y = xy(a->p[i + 1]), z = xy(b->p[j]), w = xy(b->p[j + 1]);
    return overlaps(bounds(x, y), bounds(z, w)) && seg_isect(x, y, z, w, t, u);
}

static int floats(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}
static int ranges(const void *a, const void *b) {
    float x = ((const Range *)a)->a, y = ((const Range *)b)->a;
    return (x > y) - (x < y);
}

static float *junctions(const Line *lines, int n, int which) {
    const Line *l = &lines[which];
    const Path *p = &l->path;
    float *out = NULL;
    for (int j = 0; j < n; j++) {
        const Line *other = &lines[j];
        const Path *q = &other->path;
        if (!overlaps(l->box, other->box)) continue;
        for (int a = 0; a + 1 < arrlen(p->p); a++) {
            if (!overlaps(bounds(xy(p->p[a]), xy(p->p[a + 1])), other->box)) continue;
            for (int b = j == which ? a + 2 : 0; b + 1 < arrlen(q->p); b++) {
                if (which == j && l->closed && a == 0 && b + 2 == arrlen(q->p)) continue;
                float t, u;
                if (!cross(p, a, q, b, &t, &u)) continue;
                arrput(out, along(p, a, t));
                if (which == j) arrput(out, along(p, b, u));
            }
        }
    }
    for (int i = 0; i < arrlen(out); i++) {
        if (l->closed && out[i] > p->len - CUT_EPS) out[i] = 0;
    }
    if (arrlen(out)) qsort(out, (size_t)arrlen(out), sizeof(float), floats);
    int keep = 0;
    for (int i = 0; i < arrlen(out); i++) {
        if (!l->closed && (out[i] <= CUT_EPS || out[i] >= p->len - CUT_EPS)) continue;
        if (!keep || out[i] - out[keep - 1] > CUT_EPS) out[keep++] = out[i];
    }
    if (out) arrsetlen(out, keep);
    return out;
}

static bool interval_at(const Line *line, const float *cuts, float s, Range *out) {
    int n = (int)arrlen(cuts);
    // Without an actual boundary, there is no well-defined excess to trim.
    if (n < (line->closed ? 2 : 1)) return false;
    float len = line->path.len;
    if (line->closed && s > len - CUT_EPS) s = 0;
    float a = line->closed ? cuts[n - 1] - len : 0;
    float b = line->closed ? cuts[0] + len : len;
    for (int i = 0; i < n; i++) {
        if (fabsf(cuts[i] - s) <= CUT_EPS) return false; // a hit exactly on a junction is ambiguous
        if (cuts[i] < s) a = cuts[i];
        if (cuts[i] > s) { b = cuts[i]; break; }
    }
    *out = (Range){a, b};
    return b - a > CUT_EPS;
}

static void mark(Line *l, Range r) {
    float len = l->path.len;
    if (r.a < 0) { arrput(l->remove, ((Range){r.a + len, len})); r.a = 0; }
    if (r.b > len) { arrput(l->remove, ((Range){0, r.b - len})); r.b = len; }
    arrput(l->remove, r);
}

static void append_points(SPt **dst, const Path *p, float a, float b, bool first) {
    if (first) arrput(*dst, path_at(p, a));
    for (int i = 0; i < arrlen(p->p); i++) if (p->s[i] > a && p->s[i] < b) arrput(*dst, p->p[i]);
    arrput(*dst, path_at(p, b));
}

static Item survivor(Line *l, const Item *style, Range r, float wrapped_end) {
    SPt *points = NULL;
    append_points(&points, &l->path, r.a, r.b, true);
    if (wrapped_end > 0) append_points(&points, &l->path, 0, wrapped_end, false);
    Item out = stroke_from_dense(points, (int)arrlen(points), style, 0.025f);
    // These are already points on the original curve. Don't round them again at the cut.
    out.flags |= ITF_LINEAR;
    arrfree(points);
    return out;
}

static void apply_line(Line *l) {
    float previous = 0, len = l->path.len;
    Range *keep = NULL;
    qsort(l->remove, (size_t)arrlen(l->remove), sizeof(Range), ranges);
    for (int i = 0; i < arrlen(l->remove); i++) {
        Range r = l->remove[i];
        if (r.a > previous + CUT_EPS) arrput(keep, ((Range){previous, r.a}));
        previous = MAX(previous, r.b);
    }
    if (previous < len - CUT_EPS) arrput(keep, ((Range){previous, len}));

    Drawing *dr = l->drawing;
    const Item *source = &dr->items[l->index];
    Item *pieces = NULL;
    int first = 0, last = (int)arrlen(keep) - 1;
    if (l->closed && last > 0 && keep[0].a == 0 && keep[last].b == len) {
        Item out = survivor(l, source, keep[last], keep[0].b);
        arrput(pieces, out);
        first++; last--;
    }
    for (int i = first; i <= last; i++) { Item out = survivor(l, source, keep[i], 0); arrput(pieces, out); }
    item_free(&dr->items[l->index]);
    arrdel(dr->items, l->index);
    for (int i = (int)arrlen(pieces) - 1; i >= 0; i--) arrins(dr->items, l->index, pieces[i]);
    arrfree(pieces);
    arrfree(keep);
}

int cutter_sweep(Doc *d, const V2 *gesture, int count, int mode, bool all_layers) {
    if (!d || count < 2) return 0;
    Timeline *tl = doc_tl(d);
    Line *lines = NULL;
    Drawing **seen = NULL;
    Box area = bounds(gesture[0], gesture[0]);
    for (int i = 1; i < count; i++) include(&area, gesture[i]);

    // Gather the original lines in top-to-bottom order. Locked layers can define boundaries,
    // but their artwork is never a cutting target.
    for (int li = 0; li < arrlen(tl->layers); li++) {
        Layer *layer = &tl->layers[li];
        if ((!all_layers && layer->id != tl->active) || !doc_drawable(layer) || doc_hidden(d, layer)) continue;
        Drawing *dr = doc_drawing_at(d, layer, tl->frame);
        if (!dr) continue;
        bool duplicate = false;
        for (int i = 0; i < arrlen(seen); i++) if (seen[i] == dr) { duplicate = true; break; }
        if (duplicate) continue;
        arrput(seen, dr);
        for (int i = (int)arrlen(dr->items) - 1; i >= 0; i--) {
            const Item *it = &dr->items[i];
            if (it->kind != IT_STROKE || it->erase || arrlen(it->pts) < 2) continue;
            Path p = cut_path(it);
            if (p.len <= CUT_EPS) { path_free(&p); continue; }
            Box box = bounds(xy(p.p[0]), xy(p.p[0]));
            for (int j = 1; j < arrlen(p.p); j++) include(&box, xy(p.p[j]));
            bool can_cut = !doc_locked(d, layer) && overlaps(area, box);
            arrput(lines, ((Line){.drawing = dr, .index = i, .target = can_cut,
                .closed = (it->flags & ITF_CLOSED) && arrlen(it->pts) > 2, .box = box, .path = p}));
        }
    }
    arrfree(seen);

    Hit best = {.time = (float)count, .line = -1};
    int n = (int)arrlen(lines);
    for (int li = 0; li < n; li++) {
        Line *l = &lines[li];
        if (!l->target) continue;
        float *cuts = NULL;
        bool have_cuts = false;
        const Path *p = &l->path;
        for (int g = 0; g + 1 < count; g++) {
            if (g > best.time || !overlaps(bounds(gesture[g], gesture[g + 1]), l->box)) continue;
            for (int i = 0; i + 1 < arrlen(p->p); i++) {
                float t, u;
                if (!seg_isect(gesture[g], gesture[g + 1], xy(p->p[i]), xy(p->p[i + 1]), &t, &u)) continue;
                Range r = {0, p->len};
                if (mode != TRIM_WHOLE && !have_cuts) {
                    cuts = junctions(lines, n, li);
                    have_cuts = true;
                }
                if (mode != TRIM_WHOLE && !interval_at(l, cuts, along(p, i, u), &r)) continue;
                if (mode == TRIM_SINGLE) {
                    if (g + t < best.time) best = (Hit){g + t, li, r};
                } else {
                    mark(l, r);
                    if (mode == TRIM_WHOLE) break;
                }
            }
            if (mode == TRIM_WHOLE && arrlen(l->remove)) break;
        }
        arrfree(cuts);
    }

    if (best.line >= 0) mark(&lines[best.line], best.interval);
    int changed = 0;
    for (int i = 0; i < n; i++) if (arrlen(lines[i].remove)) {
        if (!changed++) hist_commit(d);
        apply_line(&lines[i]);
    }
    if (changed) doc_touch(d);
    for (int i = 0; i < n; i++) { path_free(&lines[i].path); arrfree(lines[i].remove); }
    arrfree(lines);
    return changed;
}
