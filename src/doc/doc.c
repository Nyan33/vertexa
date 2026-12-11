#include "doc/doc.h"

const char *LAYER_TYPE_NAMES[LT_COUNT] = {"Vector", "Raster", "Camera", "Audio", "Folder", "Mask", "Guide", "Reference"};
const char *BLEND_NAMES[BLEND_COUNT] = {"Normal", "Layer", "Darken", "Multiply", "Lighten", "Screen", "Overlay", "Hard Light",
                                        "Add", "Subtract", "Difference", "Invert", "Alpha", "Erase"};

static const u32 LABEL_RGB[] = {0xff5d73, 0xffb347, 0x46c2ff, 0x8b7bff, 0x3ddc97, 0xff8a65, 0x9aa0a6, 0x5ec2b7};

/* ── items ── */

Color gradient_sample(const GStop *stops, int count, float pos) {
    if (!count) return 0;
    if (pos >= stops[count - 1].pos) return stops[count - 1].c;
    if (pos <= stops[0].pos) return stops[0].c;
    for (int i = 1; i < count; i++) {
        if (pos < stops[i].pos) {
            float t = (pos - stops[i - 1].pos) / (stops[i].pos - stops[i - 1].pos);
            return col_mix(stops[i - 1].c, stops[i].c, t);
        }
    }
    return stops[count - 1].c;
}

void fill_set_gradient(Item *it, u8 kind, Color second) {
    if (kind == it->grad) return;
    if (kind == GR_NONE) {
        if (arrlen(it->stops)) it->color = it->stops[0].c;
        arrfree(it->stops);
    } else if (it->grad == GR_NONE) {
        float w = MAX(1.0f, it->bx1 - it->bx0), h = MAX(1.0f, it->by1 - it->by0);
        it->m = (Mat){w / 1638.4f, 0, 0, h / 1638.4f,
                      (it->bx0 + it->bx1) * 0.5f, (it->by0 + it->by1) * 0.5f};
        it->sym = 0;
        it->spread = SP_PAD;
        arrput(it->stops, ((GStop){0, it->color}));
        arrput(it->stops, ((GStop){1, second}));
    }
    it->grad = kind;
}

int gradient_add_stop(Item *it) {
    int n = (int)arrlen(it->stops), at = -1;
    float gap = 0, pos = 0;
    for (int i = 0; i <= n; i++) {
        float a = i ? it->stops[i - 1].pos : 0;
        float b = i < n ? it->stops[i].pos : 1;
        if (b - a > gap) { gap = b - a; pos = (a + b) * 0.5f; at = i; }
    }
    if (at < 0) return -1;
    Color c = n ? gradient_sample(it->stops, n, pos) : it->color;
    arrins(it->stops, at, ((GStop){pos, c}));
    return at;
}

bool gradient_remove_stop(Item *it, int index) {
    if (arrlen(it->stops) <= 2 || index < 0 || index >= arrlen(it->stops)) return false;
    arrdel(it->stops, index);
    return true;
}

bool gradient_move_stop(Item *it, int index, float pos) {
    int n = (int)arrlen(it->stops);
    if (index < 0 || index >= n) return false;
    pos = clampf(pos, index > 0 ? it->stops[index - 1].pos : 0,
                     index + 1 < n ? it->stops[index + 1].pos : 1);
    if (it->stops[index].pos == pos) return false;
    it->stops[index].pos = pos;
    return true;
}

void item_free(Item *it) { arrfree(it->pts); arrfree(it->poly); arrfree(it->starts); arrfree(it->filters); arrfree(it->stops); free(it->text); it->text = NULL; }

const char *FILTER_NAMES[FX_COUNT] = {"Blur", "Glow", "Drop Shadow", "Adjust Color"};

/* ── eases ── */

const char *EASE_NAMES[EASE_COUNT] = {"None", "Classic", "Quad", "Cubic", "Quart", "Quint", "Sine", "Back", "Circ",
                                      "Bounce", "Elastic", "Custom"};
static float ease_in(int e, float t) {   // the "in" form of a family
    switch (e) {
    case EASE_QUAD: return t * t;
    case EASE_CUBIC: return t * t * t;
    case EASE_QUART: return t * t * t * t;
    case EASE_QUINT: return t * t * t * t * t;
    case EASE_SINE: return 1 - cosf(t * VX_PI / 2);
    case EASE_BACK: { const float c1 = 1.70158f, c3 = c1 + 1; return c3 * t * t * t - c1 * t * t; }
    case EASE_CIRC: return 1 - sqrtf(MAX(0, 1 - t * t));
    case EASE_BOUNCE: {
        float u = 1 - t, b;   // the out bounce, mirrored
        const float n1 = 7.5625f, d1 = 2.75f;
        if (u < 1 / d1) b = n1 * u * u;
        else if (u < 2 / d1) { u -= 1.5f / d1; b = n1 * u * u + 0.75f; }
        else if (u < 2.5f / d1) { u -= 2.25f / d1; b = n1 * u * u + 0.9375f; }
        else { u -= 2.625f / d1; b = n1 * u * u + 0.984375f; }
        return 1 - b;
    }
    case EASE_ELASTIC:
        if (t <= 0 || t >= 1) return t;
        return -powf(2, 10 * t - 10) * sinf((t * 10 - 10.75f) * (2 * VX_PI / 3));
    default: return t;
    }
}
static float bez1(float a, float b, float c, float d, float u) { float v = 1 - u; return v * v * v * a + 3 * v * v * u * b + 3 * v * u * u * c + u * u * u * d; }
static float ease_custom(const Key *k, float t) {
    int segs = (k->nez - 1) / 3;
    for (int s = 0; s < segs; s++) {
        const V2 *p = &k->ez[s * 3];
        if (t > p[3].x && s + 1 < segs) continue;
        float lo = 0, hi = 1;   // the curve's x grows with u: find the u where x = t
        for (int i = 0; i < 30; i++) { float mid = (lo + hi) / 2; if (bez1(p[0].x, p[1].x, p[2].x, p[3].x, mid) < t) lo = mid; else hi = mid; }
        return bez1(p[0].y, p[1].y, p[2].y, p[3].y, (lo + hi) / 2);
    }
    return t;
}
float key_ease(const Key *k, float t) {
    t = clampf(t, 0, 1);
    switch (k->ease) {
    case EASE_NONE: return t;
    case EASE_CLASSIC: { float e = clampf(k->ease_amt / 100, -1, 1); return t + e * t * (1 - t); }   // Flash: out > 0, in < 0
    case EASE_CUSTOM: return k->nez >= 4 ? ease_custom(k, t) : t;
    default:
        if (k->ease_dir == EASE_IN) return ease_in(k->ease, t);
        if (k->ease_dir == EASE_OUT) return 1 - ease_in(k->ease, 1 - t);
        return t < 0.5f ? ease_in(k->ease, 2 * t) / 2 : 1 - ease_in(k->ease, 2 - 2 * t) / 2;
    }
}
typedef struct { float tx, ty, rot, sx, sy, k; } Decomp;
static Decomp decompose(Mat m) {
    Decomp o;
    o.tx = m.tx; o.ty = m.ty;
    o.sx = hypotf(m.a, m.b);
    o.rot = atan2f(m.b, m.a);
    float c = cosf(o.rot), s = sinf(o.rot);
    // R(-rot) * [a c; b d] = [sx k; 0 sy]
    o.k = c * m.c + s * m.d;
    o.sy = -s * m.c + c * m.d;
    return o;
}
static Mat compose(Decomp o) {
    float c = cosf(o.rot), s = sinf(o.rot);
    return (Mat){c * o.sx, s * o.sx, c * o.k - s * o.sy, s * o.k + c * o.sy, o.tx, o.ty};
}
Mat doc_tween_matrix(Mat a, Mat b, float t) {
    Decomp A = decompose(a), B = decompose(b), o;
    float dr = B.rot - A.rot;
    while (dr > VX_PI) dr -= 2 * VX_PI;
    while (dr < -VX_PI) dr += 2 * VX_PI;
    o.tx = lerpf(A.tx, B.tx, t); o.ty = lerpf(A.ty, B.ty, t); o.rot = A.rot + dr * t;
    o.sx = lerpf(A.sx, B.sx, t); o.sy = lerpf(A.sy, B.sy, t); o.k = lerpf(A.k, B.k, t);
    return compose(o);
}
void key_ease_custom_default(Key *k) {
    k->nez = 4;
    k->ez[0] = v2(0, 0); k->ez[1] = v2(0.4f, 0); k->ez[2] = v2(0.6f, 1); k->ez[3] = v2(1, 1);
}
bool ease_from_name(const char *m, u8 *ease, u8 *dir) {
    static const char *fam[] = {"quad", "cubic", "quart", "quint", "sine", "back", "circ", "bounce", "elastic"};
    if (!m) return false;
    for (int i = 0; i < COUNT(fam); i++) {
        size_t n = strlen(fam[i]);
        if (strncmp(m, fam[i], n)) continue;
        const char *r = m + n;
        *ease = (u8)(EASE_QUAD + i);
        *dir = !strcmp(r, "In") ? EASE_IN : !strcmp(r, "Out") ? EASE_OUT : EASE_INOUT;
        return true;
    }
    return false;
}

void colorfx_update(ColorFx *c) {
    float t = clampf(c->amount, -1, 1);
    float rgb[3] = {(c->tint & 255) / 255.0f, ((c->tint >> 8) & 255) / 255.0f, ((c->tint >> 16) & 255) / 255.0f};
    if (c->kind == CX_BRIGHTNESS)   // towards black or white
        for (int i = 0; i < 3; i++) { c->mul[i] = 1 - fabsf(t); c->add[i] = t > 0 ? t : 0; }
    else if (c->kind == CX_TINT)
        for (int i = 0; i < 3; i++) { c->mul[i] = 1 - clampf(t, 0, 1); c->add[i] = rgb[i] * clampf(t, 0, 1); }
    else if (c->kind == CX_NONE)
        for (int i = 0; i < 3; i++) { c->mul[i] = 1; c->add[i] = 0; }
    if (c->kind != CX_ADVANCED) { c->mul[3] = 1; c->add[3] = 0; }
}
void stroke_free(Stroke *s) { item_free(s); }

Item item_copy(const Item *it) {
    Item o = *it;
    o.pts = NULL; o.poly = NULL; o.starts = NULL;   // (filters and stops below)
    if (arrlen(it->pts)) memcpy(arraddnptr(o.pts, arrlen(it->pts)), it->pts, sizeof(SPt) * arrlen(it->pts));
    if (arrlen(it->poly)) memcpy(arraddnptr(o.poly, arrlen(it->poly)), it->poly, sizeof(V2) * arrlen(it->poly));
    if (arrlen(it->starts)) memcpy(arraddnptr(o.starts, arrlen(it->starts)), it->starts, sizeof(int) * arrlen(it->starts));
    o.filters = NULL; o.stops = NULL;
    if (arrlen(it->filters)) memcpy(arraddnptr(o.filters, arrlen(it->filters)), it->filters, sizeof(Filter) * arrlen(it->filters));
    if (arrlen(it->stops)) memcpy(arraddnptr(o.stops, arrlen(it->stops)), it->stops, sizeof(GStop) * arrlen(it->stops));
    o.text = NULL;
    if (it->text) { size_t n = strlen(it->text) + 1; o.text = malloc(n); memcpy(o.text, it->text, n); }
    return o;
}

void item_bounds(Item *it) {
    it->bx0 = it->by0 = 1e30f; it->bx1 = it->by1 = -1e30f;
    if (it->kind == IT_STROKE) {
        float k = it->tip == TIP_ROUND ? 1.0f : 1.42f;
        for (ptrdiff_t i = 0; i < arrlen(it->pts); i++) {
            SPt p = it->pts[i];
            it->bx0 = MIN(it->bx0, p.x - p.r * k); it->by0 = MIN(it->by0, p.y - p.r * k);
            it->bx1 = MAX(it->bx1, p.x + p.r * k); it->by1 = MAX(it->by1, p.y + p.r * k);
        }
    } else if (it->kind == IT_FILL || it->kind == IT_TEXT) {
        for (ptrdiff_t i = 0; i < arrlen(it->poly); i++) {
            V2 p = it->poly[i];
            it->bx0 = MIN(it->bx0, p.x); it->by0 = MIN(it->by0, p.y);
            it->bx1 = MAX(it->bx1, p.x); it->by1 = MAX(it->by1, p.y);
        }
    }
}
void stroke_bounds(Stroke *s) { item_bounds(s); }

/* ── timelines ── */

static void timeline_free(Timeline *t) {
    for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) arrfree(t->layers[i].keys);
    arrfree(t->layers);
    t->layers = NULL;
}
static Timeline timeline_copy(const Timeline *s) {
    Timeline t = *s;
    t.layers = NULL;
    for (ptrdiff_t i = 0; i < arrlen(s->layers); i++) {
        Layer l = s->layers[i];
        l.keys = NULL;
        if (arrlen(s->layers[i].keys)) memcpy(arraddnptr(l.keys, arrlen(s->layers[i].keys)), s->layers[i].keys, sizeof(Key) * arrlen(s->layers[i].keys));
        arrput(t.layers, l);
    }
    return t;
}

Timeline *doc_tl(Doc *d) {
    if (d->nedit) { Symbol *s = doc_symbol(d, d->edit[d->nedit - 1]); if (s) return &s->tl; }
    return &d->scene;
}
Symbol *doc_symbol(Doc *d, int id) {
    for (ptrdiff_t i = 0; i < arrlen(d->symbols); i++) if (d->symbols[i].id == id) return &d->symbols[i];
    return NULL;
}
Timeline *doc_symbol_tl(Doc *d, int id) { Symbol *s = doc_symbol(d, id); return s ? &s->tl : NULL; }
int doc_editing(Doc *d) { return d->nedit ? d->edit[d->nedit - 1] : 0; }
void doc_enter_symbol(Doc *d, int id, Mat m) {
    if (d->nedit >= COUNT(d->edit) || !doc_symbol(d, id)) return;
    d->edit_m[d->nedit] = m;
    d->edit[d->nedit++] = id;
    d->sel.on = false;
    doc_touch(d);
}
Mat doc_edit_matrix(Doc *d) {
    Mat m = mat_id();
    for (int i = 0; i < d->nedit; i++) m = mat_mul(m, d->edit_m[i]);
    return m;
}
void doc_exit_symbol(Doc *d) { if (d->nedit) { d->nedit--; d->sel.on = false; doc_touch(d); } }
int doc_symbol_len(Doc *d, int id) {
    Timeline *t = doc_symbol_tl(d, id);
    if (!t) return 1;
    int m = 1;
    for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) m = MAX(m, t->layers[i].len);
    return m;
}

int symbol_frame(Doc *d, const Item *inst, int off) {
    Symbol *s = doc_symbol(d, inst->sym);
    if (!s) return 1;
    int len = doc_symbol_len(d, inst->sym), first = CLAMP(inst->first, 1, len);
    if (s->type == SYM_MOVIECLIP || inst->loop == LOOP_SINGLE) return first;
    if (inst->loop == LOOP_ONCE) return MIN(first + off, len);
    return ((first - 1 + off) % len + len) % len + 1;
}

/* ── document ── */

static Layer make_layer(Doc *d, u8 type, const char *name);

Doc *doc_new(void) {
    Doc *d = calloc(1, sizeof(Doc));
    snprintf(d->name, sizeof(d->name), "Untitled");
    d->w = 1280; d->h = 720; d->fps = 24;
    d->loop_on = false; d->loop_a = 1; d->loop_b = 24;
    d->onion_on = false; d->onion_prev = 2; d->onion_next = 1;
    d->next_id = 1;
    d->xp.format = XF_VSLICE; d->xp.scale = 1;
    d->bg = hex(0xffffff);
    d->scene.len = 24; d->scene.frame = 1;
    Layer l = make_layer(d, LT_VECTOR, "Layer 1");
    arrput(d->scene.layers, l);
    d->scene.active = l.id;
    return d;
}

void doc_free(Doc *d) {
    if (!d) return;
    timeline_free(&d->scene);
    for (ptrdiff_t i = 0; i < arrlen(d->symbols); i++) timeline_free(&d->symbols[i].tl);
    arrfree(d->symbols);
    for (ptrdiff_t i = 0; i < arrlen(d->drawings); i++) {
        for (ptrdiff_t s = 0; s < arrlen(d->drawings[i].items); s++) item_free(&d->drawings[i].items[s]);
        arrfree(d->drawings[i].items);
    }
    arrfree(d->drawings);
    arrfree(d->bitmaps);
    for (ptrdiff_t i = 0; i < arrlen(d->bones); i++) {
        arrfree(d->bones[i].keys);
        arrfree(d->bones[i].targets);
    }
    arrfree(d->bones);
    for (int i = 0; i < arrlen(d->warps); i++) arrfree(d->warps[i].keys);
    arrfree(d->warps);
    arrfree(d->xp.clips);
    free(d);
}

Doc *doc_clone(const Doc *src) {
    Doc *d = malloc(sizeof(Doc));
    *d = *src;
    d->scene = timeline_copy(&src->scene);
    d->bones = NULL;
    for (ptrdiff_t i = 0; i < arrlen(src->bones); i++) {
        RigBone b = src->bones[i];
        b.keys = NULL;
        if (arrlen(src->bones[i].keys))
            memcpy(arraddnptr(b.keys, arrlen(src->bones[i].keys)), src->bones[i].keys,
                   sizeof(RigKey) * arrlen(src->bones[i].keys));
        b.targets = NULL;
        if (arrlen(src->bones[i].targets))
            memcpy(arraddnptr(b.targets, arrlen(src->bones[i].targets)), src->bones[i].targets,
                   sizeof(RigTargetKey) * arrlen(src->bones[i].targets));
        arrput(d->bones, b);
    }
    d->warps = NULL;
    for (int i = 0; i < arrlen(src->warps); i++) {
        Warp w = src->warps[i]; w.keys = NULL;
        if (arrlen(src->warps[i].keys))
            memcpy(arraddnptr(w.keys, arrlen(src->warps[i].keys)), src->warps[i].keys,
                   sizeof(WarpKey) * arrlen(src->warps[i].keys));
        arrput(d->warps, w);
    }
    d->symbols = NULL;
    for (ptrdiff_t i = 0; i < arrlen(src->symbols); i++) {
        Symbol s = src->symbols[i];
        s.tl = timeline_copy(&src->symbols[i].tl);
        arrput(d->symbols, s);
    }
    d->xp.clips = NULL;
    for (ptrdiff_t i = 0; i < arrlen(src->xp.clips); i++) arrput(d->xp.clips, src->xp.clips[i]);
    d->bitmaps = NULL;
    for (ptrdiff_t i = 0; i < arrlen(src->bitmaps); i++) arrput(d->bitmaps, src->bitmaps[i]);
    d->drawings = NULL;
    for (ptrdiff_t i = 0; i < arrlen(src->drawings); i++) {
        Drawing dr = {NULL, src->drawings[i].used};
        for (ptrdiff_t s = 0; s < arrlen(src->drawings[i].items); s++) arrput(dr.items, item_copy(&src->drawings[i].items[s]));
        arrput(d->drawings, dr);
    }
    return d;
}

void doc_touch(Doc *d) { d->version++; }

/* A deformer belongs to a stable scene layer ID, independently of bones and drawings. */
Warp *warp_find(const Doc *d, int layer) {
    for (int i = 0; i < arrlen(d->warps); i++) if (d->warps[i].layer == layer) return &d->warps[i];
    return NULL;
}
Warp *warp_add(Doc *d, int layer, Rect box) {
    if (warp_find(d, layer) || arrlen(d->warps) >= WARP_MAX_LAYERS ||
        !isfinite(box.x) || !isfinite(box.y) || !isfinite(box.w) || !isfinite(box.h) ||
        fabsf(box.x) > 1e6f || fabsf(box.y) > 1e6f || box.w < 1 || box.h < 1 || box.w > 1e6f || box.h > 1e6f) return NULL;
    const Layer *l = NULL;
    for (int i = 0; i < arrlen(d->scene.layers); i++) if (d->scene.layers[i].id == layer) l = &d->scene.layers[i];
    if (!l || !doc_drawable(l)) return NULL;
    arrput(d->warps, ((Warp){.layer=layer,.box=box}));
    doc_touch(d);
    return &d->warps[arrlen(d->warps)-1];
}
bool warp_delete(Doc *d, int layer) {
    Warp *w = warp_find(d, layer);
    if (!w) return false;
    arrfree(w->keys);
    arrdel(d->warps, w - d->warps);
    doc_touch(d);
    return true;
}
static int warp_lower(const Warp *w, int frame) {
    int a = 0, b = (int)arrlen(w->keys);
    while (a < b) {
        int i = a + (b - a) / 2;
        if (w->keys[i].frame < frame) a = i + 1; else b = i;
    }
    return a;
}
bool warp_has_key(const Warp *w, int frame) {
    int i = warp_lower(w, frame);
    return i < arrlen(w->keys) && w->keys[i].frame == frame;
}
bool warp_put_key(Doc *d, Warp *w, WarpKey k) {
    if (!w || k.frame < 1 || k.frame > RIG_MAX_KEYS) return false;
    for (int i = 0; i < WARP_POINTS; i++)
        if (!isfinite(k.offset[i].x) || !isfinite(k.offset[i].y) ||
            fabsf(k.offset[i].x) > 1e6f || fabsf(k.offset[i].y) > 1e6f) return false;
    int i = warp_lower(w, k.frame);
    if (i < arrlen(w->keys) && w->keys[i].frame == k.frame) w->keys[i] = k;
    else if (arrlen(w->keys) < WARP_MAX_KEYS) arrins(w->keys, i, k);
    else return false;
    doc_touch(d);
    return true;
}
bool warp_delete_key(Doc *d, Warp *w, int frame) {
    if (!w || !warp_has_key(w, frame)) return false;
    arrdel(w->keys, warp_lower(w, frame));
    doc_touch(d);
    return true;
}
WarpKey warp_at(const Warp *w, int frame) {
    WarpKey a = {.frame=1};
    if (!w || frame < 1) return a;
    int i = warp_lower(w, frame);
    if (i < arrlen(w->keys) && w->keys[i].frame == frame) return w->keys[i];
    if (i) a = w->keys[i - 1];
    if (i < arrlen(w->keys) && frame > a.frame) {
        const WarpKey *b = &w->keys[i];
        float f = (frame - a.frame) / (float)(b->frame - a.frame);
        for (int p = 0; p < WARP_POINTS; p++)
            a.offset[p] = v2(lerpf(a.offset[p].x, b->offset[p].x, f), lerpf(a.offset[p].y, b->offset[p].y, f));
    }
    a.frame = frame;
    return a;
}
/* Drivers read the evaluated local angle, not raw FK keys. The parent
   rotation cancels, including when a live constraint poses either bone. */
float rig_pose_angle(const Doc *d, int bone, const RigMatrix *pose) {
    if (!pose || bone <= 0 || bone > arrlen(d->bones)) return 0;
    int parent = d->bones[bone - 1].parent;
    if (parent < 0 || parent >= bone) return 0;
    Mat child = pose[bone].posed, par = pose[parent].posed;
    return remainderf(atan2f(child.b, child.a) - atan2f(par.b, par.a) - d->bones[bone - 1].angle, 2 * VX_PI);
}
float warp_corrective_weight(const Doc *d, const Warp *w, const RigMatrix *pose) {
    if (!w || !pose || !w->corrective.driver || fabsf(w->corrective.angle) < .001f) return 0;
    return CLAMP(rig_pose_angle(d, w->corrective.driver, pose) / w->corrective.angle, 0.f, 1.f);
}
WarpKey warp_evaluate(const Doc *d, const Warp *w, int frame, const RigMatrix *pose) {
    WarpKey k = warp_at(w, frame);
    float t = warp_corrective_weight(d, w, pose);
    if (t > 0) for (int i = 0; i < WARP_POINTS; i++) {
        k.offset[i].x += t * w->corrective.offset[i].x;
        k.offset[i].y += t * w->corrective.offset[i].y;
    }
    return k;
}
bool warp_set_corrective(Doc *d, Warp *w, WarpCorrective c) {
    if (!w || c.driver < 0 || c.driver > arrlen(d->bones) || !isfinite(c.angle) ||
        (c.driver && (fabsf(c.angle) < .001f || fabsf(c.angle) > VX_PI))) return false;
    for (int i = 0; i < WARP_POINTS; i++) if (!isfinite(c.offset[i].x) || !isfinite(c.offset[i].y) ||
        fabsf(c.offset[i].x) > 1e6f || fabsf(c.offset[i].y) > 1e6f) return false;
    w->corrective = c.driver ? c : (WarpCorrective){0};
    doc_touch(d);
    return true;
}
V2 warp_node(const Warp *w, int i) {
    return v2(w->box.x + w->box.w * (i % WARP_SIDE) * .5f,
              w->box.y + w->box.h * (i / WARP_SIDE) * .5f);
}
// Interpolating Hermite spline through three nodes, with continuous first
// derivatives at the center. Linear extrapolated endpoint tangents.
static float warp_spline(float a, float b, float c, float t) {
    float x = t * 2, mid = (c-a)*.5f;
    if (x > 1) return b + (x-1)*(mid + (x-1)*(c-b-mid)*(3-x));
    // p0=a, p1=b, tangent0=(b-a), tangent1=mid
    return a + x*((b-a) + x*(x-1)*(mid-(b-a)));
}
V2 warp_point(const Warp *w, const WarpKey *k, V2 p) {
    float u = (p.x-w->box.x)/w->box.w, v = (p.y-w->box.y)/w->box.h;
    float x = clampf(u,0,1), y = clampf(v,0,1);
    float t = clampf(1-2*MAX(fabsf(u-x),fabsf(v-y)),0,1);
    if (t <= 0) return p;
    t = t*t*(3-2*t);
    float dx[3],dy[3];
    for (int j = 0; j < WARP_SIDE; j++) {
        const V2 *r = &k->offset[j * WARP_SIDE];
        dx[j] = warp_spline(r[0].x,r[1].x,r[2].x,x);
        dy[j] = warp_spline(r[0].y,r[1].y,r[2].y,x);
    }
    return v2(p.x + t*warp_spline(dx[0],dx[1],dx[2],y), p.y + t*warp_spline(dy[0],dy[1],dy[2],y));
}
float warp_max_offset(const WarpKey *k) {
    float n = 0;
    for (int i = 0; i < WARP_POINTS; i++) n = MAX(n, hypotf(k->offset[i].x,k->offset[i].y));
    // Tensor cubic interpolation has a small overshoot; bound both axes conservatively.
    return n * 1.5f;
}

/* Rig transforms are in parent coordinates. An attached drawing keeps its rest-space coordinates. */
static Mat rig_bone_matrix(V2 origin, float angle) {
    return mat_mul(mat_tr(origin.x, origin.y), mat_rot(angle));
}

static int rig_key_index(const RigBone *b, int frame) {
    int lo = 0, hi = (int)arrlen(b->keys);
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (b->keys[mid].frame < frame) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

RigKey rig_key_at(const RigBone *b, int frame) {
    RigKey a = {.frame = 1};
    int i = rig_key_index(b, frame);
    if (i < arrlen(b->keys) && b->keys[i].frame == frame) return b->keys[i];
    if (i) a = b->keys[i - 1];
    if (i >= arrlen(b->keys) || frame <= a.frame) { a.frame = frame; return a; }
    RigKey z = b->keys[i];
    float t = (frame - a.frame) / (float)(z.frame - a.frame);
    float turn = remainderf(z.angle - a.angle, 2 * VX_PI);
    return (RigKey){frame, a.angle + turn * t, {lerpf(a.offset.x, z.offset.x, t), lerpf(a.offset.y, z.offset.y, t)}};
}

bool rig_has_key(const RigBone *b, int frame) {
    int i = rig_key_index(b, frame);
    return i < arrlen(b->keys) && b->keys[i].frame == frame;
}

bool rig_put_key(Doc *d, int bone, RigKey k) {
    if (bone < 1 || bone > arrlen(d->bones) || k.frame < 1 || k.frame > RIG_MAX_KEYS ||
        !isfinite(k.angle) || !isfinite(k.offset.x) || !isfinite(k.offset.y)) return false;
    RigBone *b = &d->bones[bone - 1];
    int i = rig_key_index(b, k.frame);
    if (i < arrlen(b->keys) && b->keys[i].frame == k.frame) b->keys[i] = k;
    else arrins(b->keys, i, k);
    doc_touch(d);
    return true;
}

bool rig_remove_key(Doc *d, int bone, int frame) {
    if (bone < 1 || bone > arrlen(d->bones)) return false;
    RigBone *b = &d->bones[bone - 1];
    int i = rig_key_index(b, frame);
    if (i >= arrlen(b->keys) || b->keys[i].frame != frame) return false;
    arrdel(b->keys, i);
    doc_touch(d);
    return true;
}

static int rig_target_index(const RigBone *b, int frame) {
    int lo = 0, hi = (int)arrlen(b->targets);
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (b->targets[mid].frame < frame) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

RigTargetKey rig_target_at(const RigBone *b, int frame) {
    RigTargetKey k = {.frame = frame};
    if (!b || frame <= 0) return k;
    int i = rig_target_index(b, frame);
    const RigTargetKey *next = i < arrlen(b->targets) ? &b->targets[i] : NULL;
    if (next && next->frame == frame) return *next;
    if (!i) return k;
    k = b->targets[i - 1];
    // Enable and bend direction are stepped. In particular a release key never
    // moves a held target before its own frame.
    if (k.enabled && next && next->enabled) {
        float t = (frame - k.frame) / (float)(next->frame - k.frame);
        k.position.x = lerpf(k.position.x, next->position.x, t);
        k.position.y = lerpf(k.position.y, next->position.y, t);
    }
    k.frame = frame;
    return k;
}

bool rig_target_has_key(const RigBone *b, int frame) {
    if (!b) return false;
    int i = rig_target_index(b, frame);
    return i < arrlen(b->targets) && b->targets[i].frame == frame;
}

bool rig_target_can_bind(const Doc *d, int lower) {
    if (lower <= 0 || lower > arrlen(d->bones)) return false;
    int upper = d->bones[lower - 1].parent;
    if (upper <= 0 || upper >= lower) return false;
    for (int i = 1; i <= arrlen(d->bones); i++) {
        if (i == lower || !arrlen(d->bones[i - 1].targets)) continue;
        int other = d->bones[i - 1].parent;
        if (i == upper || other == upper || other == lower) return false;
    }
    return true;
}

bool rig_target_put(Doc *d, int lower, RigTargetKey k) {
    if (!rig_target_can_bind(d, lower) || k.frame < 1 || k.frame > RIG_MAX_KEYS ||
        !isfinite(k.position.x) || !isfinite(k.position.y) ||
        fabsf(k.position.x) > 1e6f || fabsf(k.position.y) > 1e6f) return false;
    RigBone *b = &d->bones[lower - 1];
    int i = rig_target_index(b, k.frame);
    if (i < arrlen(b->targets) && b->targets[i].frame == k.frame) b->targets[i] = k;
    else arrins(b->targets, i, k);
    doc_touch(d);
    return true;
}

bool rig_target_remove(Doc *d, int lower, int frame) {
    if (lower <= 0 || lower > arrlen(d->bones)) return false;
    RigBone *b = &d->bones[lower - 1];
    if (!rig_target_has_key(b, frame)) return false;
    arrdel(b->targets, rig_target_index(b, frame));
    doc_touch(d);
    return true;
}

static bool rig_ik_setup(const Doc *d, int lower, Mat parent_pose, RigKey ka, RigKey kb, RigIK *ik) {
    const RigBone *b = &d->bones[lower - 1];
    const RigBone *a = &d->bones[b->parent - 1];
    V2 v = v2(b->origin.x + kb.offset.x, b->origin.y + kb.offset.y);
    if (hypotf(v.x, v.y) < .01f || b->length < .01f) return false;
    float bend = remainderf(b->angle + kb.angle - atan2f(v.y, v.x), 2 * VX_PI);
    Mat inv = mat_mul(mat_tr(-a->origin.x - ka.offset.x, -a->origin.y - ka.offset.y), mat_inv(parent_pose));
    *ik = (RigIK){b->parent, lower, ka, kb, v, inv, a->angle, b->angle, b->length, bend < -1e-5f ? -1 : 1};
    return true;
}

void rig_evaluate(const Doc *d, int frame, RigMatrix *out) {
    int n = (int)arrlen(d->bones);
    int target_for[RIG_MAX_BONES + 1] = {0};
    RigKey local[RIG_MAX_BONES + 1] = {0};
    for (int i = 1; frame > 0 && i <= n; i++) {
        const RigBone *b = &d->bones[i - 1];
        local[i] = rig_key_at(b, frame);
        if (b->parent > 0 && b->parent < i && rig_target_at(b, frame).enabled)
            target_for[b->parent] = i;
    }
    out[0] = (RigMatrix){mat_id(), mat_id(), mat_id()};
    for (int i = 1; i <= n; i++) {
        const RigBone *b = &d->bones[i - 1];
        const RigMatrix *parent = &out[b->parent >= 0 && b->parent < i ? b->parent : 0];
        int lower = target_for[i];
        if (lower) {
            RigIK ik;
            RigTargetKey t = rig_target_at(&d->bones[lower - 1], frame);
            if (rig_ik_setup(d, lower, parent->posed, local[i], local[lower], &ik)) {
                ik.bend = 1; // Bend is explicit; underlying FK cannot flip the target path.
                rig_ik_solve(&ik, t.position, t.flip, &local[i], &local[lower]);
            }
        }
        RigKey key = local[i];
        Mat rest = mat_mul(parent->rest, rig_bone_matrix(b->origin, b->angle));
        Mat posed = mat_mul(parent->posed, rig_bone_matrix(v2(b->origin.x + key.offset.x, b->origin.y + key.offset.y), b->angle + key.angle));
        out[i] = (RigMatrix){rest, posed, mat_mul(posed, mat_inv(rest))};
    }
}

bool rig_target_release(Doc *d, int lower, int frame, bool match_pose) {
    if (frame < 1 || frame > RIG_MAX_KEYS || !rig_target_can_bind(d, lower)) return false;
    const RigBone *b = &d->bones[lower - 1];
    RigTargetKey release = rig_target_at(b, frame);
    if (!release.enabled) return false;

    // A disabled target is a step, not an interpolation endpoint. Ending a
    // moving pin must not flatten the approach on already animated frames.
    int i = rig_target_index(b, frame);
    if (i && b->targets[i-1].enabled && b->targets[i-1].frame < frame-1) {
        RigTargetKey prev = rig_target_at(b, frame-1);
        if (prev.position.x != b->targets[i-1].position.x || prev.position.y != b->targets[i-1].position.y)
            rig_target_put(d, lower, prev);
    }

    if (match_pose) {
        RigMatrix pose[RIG_MAX_BONES + 1];
        rig_evaluate(d, frame, pose);
        int chain[] = {b->parent, lower};
        for (int j = 0; j < 2; j++) {
            int id = chain[j];
            const RigBone *bone = &d->bones[id-1];
            RigKey key = rig_key_at(bone, frame);
            float diff = remainderf(rig_pose_angle(d,id,pose) - key.angle, 2*VX_PI);
            if (fabsf(diff) < 1e-6f) continue;
            // Do not change any original FK before release, even before the
            // pin began. Offset and rotation use the same key track.
            if (frame > 1 && !rig_has_key(bone, frame-1))
                rig_put_key(d, id, rig_key_at(bone, frame-1));
            key.angle += diff;
            rig_put_key(d, id, key);
        }
    }
    release.enabled = false;
    return rig_target_put(d, lower, release);
}

int rig_add_bone(Doc *d, int parent, V2 origin, V2 tip) {
    int n = (int)arrlen(d->bones);
    if (n >= RIG_MAX_BONES || parent < 0 || parent > n) return 0;
    RigMatrix pose[RIG_MAX_BONES + 1];
    rig_evaluate(d, 0, pose);
    Mat inv = mat_inv(pose[parent].rest);
    origin = mat_ap(inv, origin); tip = mat_ap(inv, tip);
    float dx = tip.x - origin.x, dy = tip.y - origin.y, length = hypotf(dx, dy);
    if (!isfinite(length) || length < 0.01f) return 0;
    RigBone b = {.parent = parent, .origin = origin, .angle = atan2f(dy, dx), .length = length};
    snprintf(b.name, sizeof(b.name), "Bone %d", n + 1);
    arrput(d->bones, b);
    doc_touch(d);
    return n + 1;
}

// Analytic two-link IK, baked to ordinary FK keys. Anchoring the upper joint
// and working in its parent's space also supports rotated roots and offsets.
bool rig_ik_init(const Doc *d, int bone, int frame, RigIK *ik) {
    if (bone <= 0 || bone > arrlen(d->bones) || frame < 1 || frame > RIG_MAX_KEYS) return false;
    const RigBone *b = &d->bones[bone - 1];
    if (!b->parent) return false;
    const RigBone *a = &d->bones[b->parent - 1];
    RigMatrix pose[RIG_MAX_BONES + 1];
    rig_evaluate(d, frame, pose);
    return rig_ik_setup(d, bone, pose[a->parent].posed, rig_key_at(a, frame), rig_key_at(b, frame), ik);
}

bool rig_ik_solve(const RigIK *ik, V2 target, bool flip, RigKey *a, RigKey *b) {
    V2 p = mat_ap(ik->space, target);
    double l1 = hypot(ik->joint.x, ik->joint.y), l2 = ik->length;
    double distance = hypot(p.x, p.y);
    if (!isfinite(distance)) return false;
    double d = CLAMP(distance, fabs(l1 - l2), l1 + l2);
    double link = atan2(ik->joint.y, ik->joint.x);
    double turn = acos(CLAMP((d*d - l1*l1 - l2*l2) / (2*l1*l2), -1.0, 1.0))
                * ik->bend * (flip ? -1 : 1);
    // At the shoulder the aim is undefined (an exactly folded equal-length
    // arm can have ANY elbow direction). Preserve its existing upper heading
    // instead of letting the sign of sin(pi) rotate the elbow arbitrarily.
    double heading = ik->rest_a + ik->a.angle + link;
    if (distance > MAX(1e-6, (l1 + l2) * 2e-7))
        heading = atan2(p.y, p.x) - atan2(l2*sin(turn), l1 + l2*cos(turn));
    *a = ik->a; *b = ik->b;
    a->angle += remainderf(heading - link - ik->rest_a - a->angle, 2 * VX_PI);
    b->angle += remainderf(link + turn - ik->rest_b - b->angle, 2 * VX_PI);
    return isfinite(a->angle) && isfinite(b->angle);
}

bool rig_adjust_rest(Doc *d, int bone, V2 at, bool tip) {
    int n = (int)arrlen(d->bones);
    if (bone < 1 || bone > n || !isfinite(at.x) || !isfinite(at.y)) return false;
    RigMatrix pose[RIG_MAX_BONES + 1];
    rig_evaluate(d, 0, pose);
    RigBone *b = &d->bones[bone - 1];
    V2 q = mat_ap(mat_inv(pose[b->parent].rest), at);
    if (!tip) b->origin = q;
    else {
        float dx = q.x - b->origin.x, dy = q.y - b->origin.y, length = hypotf(dx, dy);
        if (!isfinite(length) || length < .01f) return false;
        float old_length = b->length, angle = atan2f(dy, dx);
        Mat new_inv = mat_inv(mat_mul(pose[b->parent].rest, rig_bone_matrix(b->origin, angle)));
        for (int i = bone; i < n; i++) if (d->bones[i].parent == bone) {
            RigBone *child = &d->bones[i];
            bool joined = hypotf(child->origin.x - old_length, child->origin.y) < .1f;
            V2 world = v2(pose[i+1].rest.tx, pose[i+1].rest.ty);
            child->origin = joined ? v2(length, 0) : mat_ap(new_inv, world);
            child->angle = remainderf(child->angle + b->angle - angle, 2 * VX_PI);
        }
        b->angle = angle;
        b->length = length;
    }
    doc_touch(d);
    return true;
}

bool rig_can_reparent(const Doc *d, int bone, int parent) {
    int n = (int)arrlen(d->bones);
    if (bone < 1 || bone > n || parent < 0 || parent > n || d->bones[bone - 1].parent == parent) return false;
    for (int i = 0; i < n; i++) if (arrlen(d->bones[i].keys) || arrlen(d->bones[i].targets)) return false;
    for (int p = parent; p; p = d->bones[p-1].parent) if (p == bone) return false;
    return true;
}

int rig_reparent(Doc *d, int bone, int parent) {
    if (!rig_can_reparent(d, bone, parent)) return 0;
    int n = (int)arrlen(d->bones), map[RIG_MAX_BONES + 1] = {0};
    RigMatrix pose[RIG_MAX_BONES + 1];
    RigBone next[RIG_MAX_BONES];
    rig_evaluate(d, 0, pose);
    Mat m = mat_mul(mat_inv(pose[parent].rest), pose[bone].rest);
    d->bones[bone-1].origin = v2(m.tx, m.ty);
    d->bones[bone-1].angle = atan2f(m.b, m.a);
    d->bones[bone-1].parent = parent;
    // Maintain parent-before-child serialization order and stable sibling ordering.
    for (int j = 0; j < n; j++) for (int i = 1; i <= n; i++) {
        RigBone b = d->bones[i-1];
        if (map[i] || (b.parent && !map[b.parent])) continue;
        map[i] = j + 1;
        b.parent = map[b.parent];
        next[j] = b;
        break;
    }
    memcpy(d->bones, next, n * sizeof(*next));
    for (int i = 0; i < arrlen(d->scene.layers); i++) {
        int *binding = &d->scene.layers[i].rig_bone;
        if (*binding > 0 && *binding <= n) *binding = map[*binding];
    }
    for (int i = 0; i < arrlen(d->warps); i++) {
        int *driver = &d->warps[i].corrective.driver;
        if (*driver > 0 && *driver <= n) *driver = map[*driver];
    }
    doc_touch(d);
    return map[bone];
}

bool rig_delete_bone(Doc *d, int bone) {
    if (bone < 1 || bone > arrlen(d->bones)) return false;
    for (int i = 0; i < arrlen(d->bones); i++) if (d->bones[i].parent == bone) return false;
    arrfree(d->bones[bone - 1].keys);
    arrfree(d->bones[bone - 1].targets);
    arrdel(d->bones, bone - 1);
    for (int i = 0; i < arrlen(d->bones); i++) if (d->bones[i].parent > bone) d->bones[i].parent--;
    for (int i = 0; i < arrlen(d->scene.layers); i++) {
        int *binding = &d->scene.layers[i].rig_bone;
        if (*binding == bone) *binding = 0;
        else if (*binding > bone) --*binding;
    }
    for (int i = 0; i < arrlen(d->warps); i++) {
        WarpCorrective *c = &d->warps[i].corrective;
        if (c->driver == bone) *c = (WarpCorrective){0};
        else if (c->driver > bone) c->driver--;
    }
    doc_touch(d);
    return true;
}

int rig_layer_bone(Timeline *t, const Layer *l, int count) {
    for (int n = 0; l && n < 64; n++) {
        if (l->rig_bone == -1) return 0;   // explicit override: stay in rest space
        if (l->rig_bone > 0 && l->rig_bone <= count) return l->rig_bone;
        int id = l->parent;
        l = NULL;
        if (id) for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) {
            if (t->layers[i].id == id) { l = &t->layers[i]; break; }
        }
    }
    return 0;
}

// The timeline UI requests a snapshot only for the first actual change in a drag.
bool doc_set_timing(Doc *d, int len, int loop_a, int loop_b, bool snapshot) {
    Timeline *t = doc_tl(d);
    if (t->len == len && d->loop_a == loop_a && d->loop_b == loop_b) return false;
    if (snapshot) hist_commit(d);
    t->len = len;
    d->loop_a = loop_a;
    d->loop_b = loop_b;
    doc_touch(d);
    return true;
}

Layer *doc_layer(Doc *d, int id) {
    Timeline *t = doc_tl(d);
    for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) if (t->layers[i].id == id) return &t->layers[i];
    return NULL;
}
int doc_layer_index(Doc *d, int id) {
    Timeline *t = doc_tl(d);
    for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) if (t->layers[i].id == id) return (int)i;
    return -1;
}
Layer *doc_active(Doc *d) { return doc_layer(d, doc_tl(d)->active); }
Layer *doc_parent(Doc *d, const Layer *l) { return l->parent ? doc_layer(d, l->parent) : NULL; }
int doc_depth(Doc *d, const Layer *l) { int n = 0; for (Layer *p = doc_parent(d, l); p; p = doc_parent(d, p)) n++; return n; }
// hiding a mask turns the masking off; it doesn't hide the layers it masks
bool doc_hidden(Doc *d, const Layer *l) {
    for (int guard = 0; l && guard < 64; guard++) {
        if (l->hidden) return true;
        Layer *p = doc_parent(d, l);
        if (p && p->type == LT_MASK) p = doc_parent(d, p);
        l = p;
    }
    return false;
}
bool doc_locked(Doc *d, const Layer *l) { for (; l; l = doc_parent(d, l)) if (l->locked) return true; return false; }
bool doc_drawable(const Layer *l) { return l->type == LT_VECTOR || l->type == LT_RASTER || l->type == LT_MASK || l->type == LT_GUIDE; }

static bool collapsed_away(Doc *d, const Layer *l) {
    for (Layer *p = doc_parent(d, l); p; p = doc_parent(d, p)) if (p->collapsed) return true;
    return false;
}
int doc_rows(Doc *d, int *out, int cap) {
    Timeline *t = doc_tl(d);
    int n = 0;
    for (ptrdiff_t i = 0; i < arrlen(t->layers) && n < cap; i++) if (!collapsed_away(d, &t->layers[i])) out[n++] = (int)i;
    return n;
}

static void expand_into(Doc *d, Layer *l, Layer **out, int *n, int cap) {
    if (*n >= cap) return;
    Timeline *t = doc_tl(d);
    if (l->type == LT_FOLDER) {
        for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) if (t->layers[i].parent == l->id) expand_into(d, &t->layers[i], out, n, cap);
        return;
    }
    for (int i = 0; i < *n; i++) if (out[i] == l) return;
    if (!doc_locked(d, l)) out[(*n)++] = l;
}
int doc_targets(Doc *d, Layer **out, int cap) {
    int n = 0;
    Timeline *t = doc_tl(d);
    if (d->sel.on) {
        int rows[512]; int nr = doc_rows(d, rows, 512);
        for (int r = d->sel.r0; r <= d->sel.r1 && r < nr; r++) expand_into(d, &t->layers[rows[r]], out, &n, cap);
    } else if (doc_active(d)) expand_into(d, doc_active(d), out, &n, cap);
    return n;
}

int doc_key_index_for(Layer *l, int f) {
    int k = -1;
    for (ptrdiff_t i = 0; i < arrlen(l->keys); i++) { if (l->keys[i].f <= f) k = (int)i; else break; }
    return k;
}
Key *doc_key_for(Layer *l, int f) {
    if (f < 1 || f > l->len) return NULL;
    int k = doc_key_index_for(l, f);
    return k >= 0 ? &l->keys[k] : NULL;
}
Key *doc_key_at(Layer *l, int f) {
    for (ptrdiff_t i = 0; i < arrlen(l->keys); i++) if (l->keys[i].f == f) return &l->keys[i];
    return NULL;
}
int doc_span_end(Layer *l, int ki) { return ki + 1 < arrlen(l->keys) ? l->keys[ki + 1].f - 1 : l->len; }
int doc_content_end(Doc *d) {
    Timeline *t = doc_tl(d);
    int m = 1;
    for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) m = MAX(m, t->layers[i].len);
    return m;
}

int doc_new_drawing(Doc *d) {
    for (ptrdiff_t i = 0; i < arrlen(d->drawings); i++) if (!d->drawings[i].used) {
        Drawing *dr = &d->drawings[i];
        for (ptrdiff_t s = 0; s < arrlen(dr->items); s++) item_free(&dr->items[s]);
        arrsetlen(dr->items, 0);   // a recycled slot must start empty
        dr->used = true;
        return (int)i;
    }
    Drawing dr = {NULL, true};
    arrput(d->drawings, dr);
    return (int)arrlen(d->drawings) - 1;
}
int doc_clone_drawing(Doc *d, int src) {
    int id = doc_new_drawing(d);
    for (ptrdiff_t s = 0; s < arrlen(d->drawings[src].items); s++) arrput(d->drawings[id].items, item_copy(&d->drawings[src].items[s]));
    return id;
}

static void sort_keys(Layer *l) {
    for (ptrdiff_t i = 1; i < arrlen(l->keys); i++) {
        Key k = l->keys[i]; ptrdiff_t j = i - 1;
        while (j >= 0 && l->keys[j].f > k.f) { l->keys[j + 1] = l->keys[j]; j--; }
        l->keys[j + 1] = k;
    }
}

static Layer make_layer(Doc *d, u8 type, const char *name) {
    Layer l = {0};
    l.id = d->next_id++;
    l.type = type;
    l.opacity = 1;
    l.color = hex(LABEL_RGB[(l.id - 1) % COUNT(LABEL_RGB)]);
    if (name) snprintf(l.name, sizeof(l.name), "%s", name);
    else if (type == LT_VECTOR) snprintf(l.name, sizeof(l.name), "Layer %d", l.id);
    else snprintf(l.name, sizeof(l.name), "%s %d", LAYER_TYPE_NAMES[type], l.id);
    if (type != LT_FOLDER) {
        Key k = {.f = 1, .d = doc_drawable(&l) ? doc_new_drawing(d) : -1};
        arrput(l.keys, k);
        l.len = 1;
    }
    return l;
}

Layer *doc_add_layer(Doc *d, u8 type, const char *name) {
    Layer l = make_layer(d, type, name);
    Timeline *t = doc_tl(d);
    int at = 0;
    Layer *act = doc_active(d);
    // above the active layer, in its folder; a folder that is active gets it as its first layer
    if (act) { at = doc_layer_index(d, act->id) + (act->type == LT_FOLDER); l.parent = act->type == LT_FOLDER ? act->id : act->parent; }
    arrins(t->layers, at, l);
    doc_touch(d);
    return &t->layers[at];
}

int doc_add_symbol(Doc *d, const char *name, u8 type) {
    Symbol s = {0};
    s.id = d->next_id++;
    s.type = type;
    snprintf(s.name, sizeof(s.name), "%s", name);
    Layer l = make_layer(d, LT_VECTOR, "Layer 1");
    arrput(s.tl.layers, l);
    s.tl.active = l.id; s.tl.frame = 1; s.tl.len = 1;
    arrput(d->symbols, s);
    doc_touch(d);
    return s.id;
}

void doc_delete_layer(Doc *d, int id) {
    Timeline *t = doc_tl(d);
    int i = doc_layer_index(d, id);
    if (i < 0 || arrlen(t->layers) <= 1) return;
    Layer *l = &t->layers[i];
    int parent = l->parent;
    for (ptrdiff_t c = 0; c < arrlen(t->layers); c++) if (t->layers[c].parent == id) t->layers[c].parent = parent;
    for (ptrdiff_t k = 0; k < arrlen(l->keys); k++) if (l->keys[k].d >= 0) d->drawings[l->keys[k].d].used = false;
    arrfree(l->keys);
    if (t == &d->scene) warp_delete(d, id);
    arrdel(t->layers, i);
    t->active = t->layers[MIN(i, (int)arrlen(t->layers) - 1)].id;
    doc_touch(d);
}

void doc_insert_frames(Doc *d, Layer **ls, int n, int f, int count) {
    for (int i = 0; i < n; i++) {
        Layer *l = ls[i];
        if (!arrlen(l->keys)) { Key k = {.f = 1, .d = doc_drawable(l) ? doc_new_drawing(d) : -1}; arrput(l->keys, k); l->len = MAX(1, f); continue; }
        if (f <= l->len) { for (ptrdiff_t k = 0; k < arrlen(l->keys); k++) if (l->keys[k].f > f) l->keys[k].f += count; l->len += count; }
        else l->len = f;
    }
    doc_touch(d);
}

void doc_remove_frames(Doc *d, Layer **ls, int n, int f0, int f1) {
    for (int i = 0; i < n; i++) {
        Layer *l = ls[i];
        for (int g = MIN(f1, l->len); g >= f0; g--) {
            int ki = -1;
            for (ptrdiff_t k = 0; k < arrlen(l->keys); k++) if (l->keys[k].f == g) ki = (int)k;
            if (ki >= 0 && doc_span_end(l, ki) == g && !(ki == 0 && arrlen(l->keys) == 1 && l->len > 1)) {
                if (l->keys[ki].d >= 0) d->drawings[l->keys[ki].d].used = false;
                arrdel(l->keys, ki);
            }
            for (ptrdiff_t k = 0; k < arrlen(l->keys); k++) if (l->keys[k].f > g) l->keys[k].f--;
            l->len--;
        }
        if (l->len <= 0 || !arrlen(l->keys)) { l->len = 0; arrsetlen(l->keys, 0); }
        else l->keys[0].f = 1;
    }
    doc_touch(d);
}

void doc_insert_key(Doc *d, Layer **ls, int n, int f, bool blank) {
    for (int i = 0; i < n; i++) {
        Layer *l = ls[i];
        if (l->type == LT_FOLDER) continue;
        Key *prev = doc_key_for(l, MIN(f, l->len));
        int prev_d = prev ? prev->d : -1; u8 prev_tw = prev ? prev->tw : TW_NONE;
        if (f > l->len) l->len = f;
        Key *at = doc_key_at(l, f);
        if (at) { if (blank && at->d >= 0) { d->drawings[at->d].used = false; at->d = -1; } continue; }
        Key k = {.f = f, .d = -1, .tw = prev_tw};
        if (doc_drawable(l)) k.d = blank ? -1 : prev_d >= 0 ? doc_clone_drawing(d, prev_d) : doc_new_drawing(d);
        Key *pk = doc_key_for(l, MIN(f, MAX(1, l->len)));
        if (pk && l->type == LT_CAMERA) memcpy(k.cam, pk->cam, sizeof(k.cam));
        arrput(l->keys, k);
        sort_keys(l);
    }
    doc_touch(d);
}

const char *doc_symbol_frame_label(Doc *d, int id, int frame) {
    Timeline *t = doc_symbol_tl(d, id);
    for (int i = 0; t && i < arrlen(t->layers); i++) {
        Key *k = doc_key_at(&t->layers[i], frame);
        if (k && *k->label) return k->label;
    }
    return "";
}

bool doc_can_pick_symbol_frame(Doc *d, Layer *l, int frame, int item, bool auto_key) {
    if (!l || !doc_drawable(l) || doc_locked(d, l) || doc_hidden(d, l)) return false;
    Key *k = doc_key_for(l, frame);
    if (!k || k->d < 0 || (auto_key && frame != k->f && k->tw != TW_NONE)) return false;
    Drawing *dr = &d->drawings[k->d];
    if (item < 0 || item >= arrlen(dr->items) || dr->items[item].kind != IT_INSTANCE) return false;
    Symbol *s = doc_symbol(d, dr->items[item].sym);
    return s && s->type == SYM_GRAPHIC;
}

// A held drawing split in two now has a new local frame zero. Preserve the
// clock of each animated Graphic when making the independent exposure.
static void continue_graphics(Doc *d, Drawing *split, int elapsed, int except) {
    for (int i = 0; i < arrlen(split->items); i++) {
        Item *other = &split->items[i];
        if (i == except || other->kind != IT_INSTANCE || other->loop == LOOP_SINGLE) continue;
        const Symbol *sym = doc_symbol(d, other->sym);
        if (sym && sym->type == SYM_GRAPHIC) other->first = symbol_frame(d, other, elapsed);
    }
}

bool doc_pick_symbol_frame(Doc *d, Layer *l, int frame, int item, int variant, bool auto_key) {
    if (!doc_can_pick_symbol_frame(d, l, frame, item, auto_key)) return false;
    Key *k = doc_key_for(l, frame);
    Item *it = &d->drawings[k->d].items[item];
    if (variant < 1 || variant > doc_symbol_len(d, it->sym)) return false;
    // Make the held drawing independent; instance and library definition remain separate.
    if (auto_key && k->f != frame) {
        int elapsed = frame - k->f;
        Layer *one[] = {l};
        doc_insert_key(d, one, 1, frame, false);
        k = doc_key_at(l, frame);
        Drawing *split = &d->drawings[k->d];
        continue_graphics(d, split, elapsed, item);
        it = &split->items[item];
    } else if (it->first == variant && it->loop == LOOP_SINGLE) return false;
    it->first = variant;
    it->loop = LOOP_SINGLE;
    doc_touch(d);
    return true;
}

void doc_clear_key(Doc *d, Layer **ls, int n, int f) {
    for (int i = 0; i < n; i++) {
        Layer *l = ls[i];
        for (ptrdiff_t k = 1; k < arrlen(l->keys); k++) if (l->keys[k].f == f) {
            if (l->keys[k].d >= 0) d->drawings[l->keys[k].d].used = false;
            arrdel(l->keys, k); break;
        }
    }
    doc_touch(d);
}

void doc_set_tween(Doc *d, Layer **ls, int n, int f0, int f1, u8 kind) {
    for (int i = 0; i < n; i++) {
        Layer *l = ls[i];
        for (ptrdiff_t k = 0; k + 1 < arrlen(l->keys); k++) {
            int e = doc_span_end(l, (int)k);
            if (l->keys[k].f <= f1 && e >= f0) l->keys[k].tw = kind;
        }
    }
    doc_touch(d);
}

Drawing *doc_drawing_for_edit(Doc *d, Layer *l, int f) {
    if (f > l->len || !arrlen(l->keys)) { Layer *one[1] = {l}; doc_insert_key(d, one, 1, f, true); }
    Key *k = doc_key_for(l, f);
    if (k->d < 0) k->d = doc_new_drawing(d);
    doc_touch(d);
    return &d->drawings[k->d];
}

Drawing *doc_drawing_at(Doc *d, Layer *l, int f) {
    Key *k = doc_key_for(l, f);
    return k && k->d >= 0 ? &d->drawings[k->d] : NULL;
}

/* ── history ── */

static History H0, *H = &H0;   // the steps of the document tab being edited
static int H_limit = 100;
void hist_bind(History *h) { H = h ? h : &H0; }
void hist_set_limit(int n) {
    H_limit = CLAMP(n, 10, 2000);
    while (arrlen(H->undo) > H_limit) { doc_free(H->undo[0]); arrdel(H->undo, 0); }
}

void hist_commit(Doc *d) {
    arrput(H->undo, doc_clone(d));
    if (arrlen(H->undo) > H_limit) { doc_free(H->undo[0]); arrdel(H->undo, 0); }
    for (ptrdiff_t i = 0; i < arrlen(H->redo); i++) doc_free(H->redo[i]);
    arrsetlen(H->redo, 0);
}
void hist_free(History *h) {
    for (ptrdiff_t i = 0; i < arrlen(h->undo); i++) doc_free(h->undo[i]);
    for (ptrdiff_t i = 0; i < arrlen(h->redo); i++) doc_free(h->redo[i]);
    arrfree(h->undo); arrfree(h->redo);
}
void hist_clear(void) { hist_free(H); }
static Doc *swap_to(Doc *cur, Doc ***from, Doc ***to) {
    if (!arrlen(*from)) return NULL;
    Doc *prev = arrpop(*from);
    arrput(*to, cur);
    prev->version = cur->version + 1;
    // keep where the user is looking
    memcpy(prev->path, cur->path, sizeof(prev->path));
    if (prev->nedit == cur->nedit) doc_tl(prev)->frame = doc_tl(cur)->frame;
    Timeline *t = doc_tl(prev);
    if (!doc_layer(prev, t->active) && arrlen(t->layers)) t->active = t->layers[0].id;
    prev->sel.on = false;
    return prev;
}
Doc *hist_undo(Doc *d) { return swap_to(d, &H->undo, &H->redo); }
Doc *hist_redo(Doc *d) { return swap_to(d, &H->redo, &H->undo); }

/* ── moving frames and layers (timeline drag and drop) ── */

typedef struct { int key, elapsed; bool start, frame; } Cell;   // one frame of a layer

// the frames f0..f1 of each layer move by df, as in Flash: keys in the block go along (with their tweens
// and labels), keys they land on are replaced, and the frames they leave continue the key before them
void doc_move_frames(Doc *d, Layer **ls, int n, int f0, int f1, int df) {
    if (!df || f1 < f0 || f0 + df < 1) return;
    for (int i = 0; i < n; i++) {
        Layer *l = ls[i];
        int L = l->len;
        if (f0 > L || !arrlen(l->keys)) continue;
        int b1 = MIN(f1, L), bn = b1 - f0 + 1, NL = MAX(L, b1 + df);
        Cell *c = calloc((size_t)NL + 2, sizeof(Cell));
        for (ptrdiff_t k = 0; k < arrlen(l->keys); k++) {
            Key *key = &l->keys[k];
            int e = doc_span_end(l, (int)k);
            for (int f = key->f; f <= e && f <= NL; f++) {
                c[f] = (Cell){(int)k, f-key->f, f == key->f, true};
            }
        }
        Cell *blk = malloc(sizeof(Cell) * (size_t)bn);
        memcpy(blk, c + f0, sizeof(Cell) * (size_t)bn);
        blk[0].start = true;
        // leave the block: those frames continue the key before it
        for (int f = f0; f <= b1; f++) c[f] = (Cell){-1, 0, f == 1, true};
        for (int j = 0; j < bn; j++) c[f0 + df + j] = blk[j];
        free(blk);
        // no holes: frames before the block that didn't exist continue the key before them
        int last = 0;
        for (int f = 1; f <= NL; f++) if (c[f].frame) last = f;
        for (int f = 1; f <= last; f++) if (!c[f].frame) c[f] = (Cell){-1, 0, f == 1, true};
        Key *moved = NULL;
        for (int f = 1; f <= last; f++) {
            if (!c[f].start) continue;
            Key k = c[f].key >= 0 ? l->keys[c[f].key] : (Key){.d=-1};
            k.f = f; // retain the actual camera, easing and label of a moved key
            if (c[f].elapsed) {
                k.label[0] = 0; // the original label stays with its own start
                if (k.d >= 0) {
                    // A fragment of a held cell becomes a separate drawing.
                    // Otherwise a later switch/edit/clear can mutate its source.
                    k.d = doc_clone_drawing(d, k.d);
                    continue_graphics(d, &d->drawings[k.d], c[f].elapsed, -1);
                }
            }
            arrput(moved, k);
        }
        for (int j = 0; j < arrlen(l->keys); j++) if (l->keys[j].d >= 0) {
            bool kept = false;
            for (int k = 0; k < arrlen(moved) && !kept; k++) kept = moved[k].d == l->keys[j].d;
            if (!kept) d->drawings[l->keys[j].d].used = false;
        }
        arrfree(l->keys);
        l->keys = moved;
        l->len = MAX(1, last);
        free(c);
    }
    doc_touch(d);
}

static bool under(Doc *d, const Layer *l, int anc) {   // l is inside folder anc (at any depth)
    for (const Layer *p = l; p && p->parent; p = doc_parent(d, p)) if (p->parent == anc) return true;
    return false;
}

// moves layers (folders with everything in them) above / into / below the reference layer
// (ref 0: to the bottom of the top level); a folder never goes into itself
bool doc_move_layers(Doc *d, const int *ids, int n, int ref, int where) {
    Timeline *t = doc_tl(d);
    int cnt = (int)arrlen(t->layers);
    bool *take = calloc((size_t)cnt + 1, 1);
    int taken = 0;
    for (int i = 0; i < cnt; i++) {
        Layer *l = &t->layers[i];
        for (int k = 0; k < n && !take[i]; k++) take[i] = l->id == ids[k] || under(d, l, ids[k]);
        taken += take[i];
    }
    Layer *rl = ref ? doc_layer(d, ref) : NULL;
    if (!taken || (ref && !rl) || (rl && take[doc_layer_index(d, ref)]) || (where == 1 && rl && rl->type != LT_FOLDER)) { free(take); return false; }
    int parent = where == 1 ? ref : rl ? rl->parent : 0;
    Layer *moved = NULL, *rest = NULL;
    for (int i = 0; i < cnt; i++) {
        Layer l = t->layers[i];
        if (!take[i]) { arrput(rest, l); continue; }
        bool top = true;   // its folder isn't moving along: it gets the new place's folder
        for (int k = 0; k < cnt; k++) if (take[k] && t->layers[k].id == l.parent) top = false;
        if (top) l.parent = parent;
        arrput(moved, l);
    }
    free(take);
    int at = (int)arrlen(rest);
    if (rl) {
        int ri = 0;
        while (ri < arrlen(rest) && rest[ri].id != ref) ri++;
        at = ri;
        if (where == 1) at = ri + 1;
        else if (where == 2) {
            at = ri + 1;
            while (at < arrlen(rest) && under(d, &rest[at], ref)) at++;   // after everything inside it
        }
    }
    Layer *out = NULL;
    for (int i = 0; i < at; i++) arrput(out, rest[i]);
    for (ptrdiff_t i = 0; i < arrlen(moved); i++) arrput(out, moved[i]);
    for (ptrdiff_t i = at; i < arrlen(rest); i++) arrput(out, rest[i]);
    arrfree(t->layers);
    t->layers = out;
    arrfree(moved); arrfree(rest);
    doc_touch(d);
    return true;
}

/* ── camera ── */

void doc_camera_default(const Doc *d, float cam[4]) { cam[0] = d->w / 2.0f; cam[1] = d->h / 2.0f; cam[2] = 1; cam[3] = 0; }

Layer *doc_camera_layer(Doc *d) {
    Timeline *t = &d->scene;
    for (ptrdiff_t i = 0; i < arrlen(t->layers); i++) {
        Layer *l = &t->layers[i];
        bool hidden = l->hidden;
        for (int pid = l->parent, guard = 0; pid && !hidden && guard < 64; guard++) {   // folders it sits in
            const Layer *p = NULL;
            for (ptrdiff_t k = 0; k < arrlen(t->layers); k++) if (t->layers[k].id == pid) p = &t->layers[k];
            if (!p) break;
            hidden = p->hidden; pid = p->parent;
        }
        if (l->type == LT_CAMERA && !hidden) return l;
    }
    return NULL;
}

static void key_cam(const Doc *d, const Key *k, float cam[4]) {
    if (k->cam[2] > 0) memcpy(cam, k->cam, sizeof(float) * 4);
    else doc_camera_default(d, cam);
}

bool doc_camera_at(Doc *d, int frame, float cam[4]) {
    Layer *l = doc_camera_layer(d);
    if (!l) return false;
    int ki = doc_key_index_for(l, MIN(frame, MAX(1, l->len)));
    if (ki < 0) { doc_camera_default(d, cam); return true; }
    Key *k = &l->keys[ki];
    key_cam(d, k, cam);
    if (k->tw == TW_CLASSIC && ki + 1 < arrlen(l->keys) && frame > k->f) {
        Key *n = &l->keys[ki + 1];
        float b[4], t = key_ease(k, (float)(frame - k->f) / (float)(n->f - k->f));
        key_cam(d, n, b);
        float dr = b[3] - cam[3];
        while (dr > VX_PI) dr -= 2 * VX_PI;
        while (dr < -VX_PI) dr += 2 * VX_PI;
        cam[0] = lerpf(cam[0], b[0], t); cam[1] = lerpf(cam[1], b[1], t);
        cam[2] = expf(lerpf(logf(cam[2]), logf(b[2]), t));   // zoom feels even when it changes in ratios
        cam[3] += dr * t;
    }
    return true;
}

Mat doc_camera_matrix(const Doc *d, const float cam[4]) {
    return mat_mul(mat_mul(mat_tr(d->w / 2.0f, d->h / 2.0f), mat_mul(mat_scale(cam[2], cam[2]), mat_rot(-cam[3]))), mat_tr(-cam[0], -cam[1]));
}

int doc_add_bitmap(Doc *d, int id) {
    for (ptrdiff_t i = 0; i < arrlen(d->bitmaps); i++) if (d->bitmaps[i] == id) return id;
    if (id) arrput(d->bitmaps, id);
    return id;
}
bool doc_delete_bitmap(Doc *d, int id) {   // only one nothing places
    for (ptrdiff_t i = 0; i < arrlen(d->drawings); i++) {
        if (!d->drawings[i].used) continue;
        for (ptrdiff_t k = 0; k < arrlen(d->drawings[i].items); k++) if ((d->drawings[i].items[k].kind == IT_BITMAP || d->drawings[i].items[k].kind == IT_FILL) && d->drawings[i].items[k].sym == id) return false;
    }
    for (ptrdiff_t i = 0; i < arrlen(d->bitmaps); i++) if (d->bitmaps[i] == id) { arrdel(d->bitmaps, i); doc_touch(d); return true; }
    return false;
}

bool doc_delete_symbol(Doc *d, int id) {   // only one nothing uses (its drawings are freed)
    for (ptrdiff_t i = 0; i < arrlen(d->drawings); i++) {
        if (!d->drawings[i].used) continue;
        for (ptrdiff_t k = 0; k < arrlen(d->drawings[i].items); k++) if (d->drawings[i].items[k].kind == IT_INSTANCE && d->drawings[i].items[k].sym == id) return false;
    }
    for (ptrdiff_t i = 0; i < arrlen(d->symbols); i++) {
        if (d->symbols[i].id != id) continue;
        Timeline *t = &d->symbols[i].tl;
        for (ptrdiff_t li = 0; li < arrlen(t->layers); li++)
            for (ptrdiff_t k = 0; k < arrlen(t->layers[li].keys); k++) if (t->layers[li].keys[k].d >= 0) d->drawings[t->layers[li].keys[k].d].used = false;
        timeline_free(t);
        arrdel(d->symbols, i);
        doc_touch(d);
        return true;
    }
    return false;
}
