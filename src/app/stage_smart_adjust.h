#ifndef VX_STAGE_SMART_ADJUST_H
#define VX_STAGE_SMART_ADJUST_H

#include "brush/smart_shape.h"

// One adjustment per drawing contact. Once the hold recognizes a shape, this
// stores its original geometry. Post-snap movement edits only the candidate,
// never the raw brush samples used for pen pressure and spacing.
typedef struct {
    SmartFit base;
    V2 down, center;
    float arc_angle;
    bool moved;
} SmartAdjust;

static V2 adjust_delta(V2 a, V2 b) { return v2(a.x - b.x, a.y - b.y); }
static V2 adjust_add(V2 a, V2 b) { return v2(a.x + b.x, a.y + b.y); }
static float adjust_length(V2 p) { return hypotf(p.x, p.y); }
static V2 adjust_turn(V2 p, float cos_a, float sin_a) {
    return v2(cos_a * p.x - sin_a * p.y, sin_a * p.x + cos_a * p.y);
}

static bool smart_adjust_active(const SmartAdjust *a, const SmartShape *shape) {
    return shape->enabled && a->base.kind != SMART_NONE;
}

static void smart_adjust_latch(SmartAdjust *a, const SmartShape *shape, V2 contact) {
    // The recognizer's anchor may lag a held fingertip by up to hold_slop.
    // Keep resizing relative to where the last real sample actually landed.
    *a = (SmartAdjust){.base = shape->fit, .down = contact};
    const SmartFit *f = &a->base;
    if (f->kind == SMART_ARC) {
        a->center = f->v[0];
        a->arc_angle = atan2f(f->v[1].y, f->v[1].x) + f->phase;
    } else if (f->kind == SMART_ELLIPSE) a->center = f->v[0];
    else if (f->kind == SMART_TRIANGLE || f->kind == SMART_QUAD) {
        for (int i = 0; i < f->sides; ++i) a->center = adjust_add(a->center, f->v[i]);
        a->center.x /= f->sides; a->center.y /= f->sides;
    }
}

static bool smart_adjust_sample(SmartAdjust *a, SmartShape *shape, V2 p) {
    if (!smart_adjust_active(a, shape)) return false;
    if (!isfinite(p.x) || !isfinite(p.y)) return true;
    const V2 drag = adjust_delta(p, a->down);
    if (!a->moved && adjust_length(drag) < shape->hold_slop) return true;
    a->moved = true;
    const SmartFit *f = &a->base;
    SmartFit *edit = &shape->fit;
    if (f->kind == SMART_LINE) {
        // Fixed start, moving end. A pointer-to-tip offset prevents the
        // fitted line from jumping to the noisy physical contact on snap.
        V2 tip = adjust_add(f->v[1], drag);
        if (adjust_length(adjust_delta(tip, f->v[0])) >= shape->unit) edit->v[1] = tip;
    } else if (f->kind == SMART_ARC) {
        // Project the moving contact onto the fitted circle. Unwrap each
        // angular step so the sweep stays continuous across the -π / +π seam.
        V2 radial = adjust_add(adjust_turn(f->v[1], cosf(f->phase), sinf(f->phase)), drag);
        if (adjust_length(radial) >= shape->unit) {
            float angle = atan2f(radial.y, radial.x);
            float step = remainderf(angle - a->arc_angle, 2 * VX_PI);
            float sign = copysignf(1, f->phase);
            edit->phase = sign * clampf(sign * (edit->phase + step), .087f, 1.96f * VX_PI);
            a->arc_angle = angle;
        }
    } else {
        // Closed shapes keep their center, aspect and corners. Transform
        // from the original rather than compounding successive input samples.
        V2 before = adjust_delta(a->down, a->center), after = adjust_delta(p, a->center);
        float start = adjust_length(before), now = adjust_length(after);
        if (start < shape->unit || now < shape->unit) return true;
        float scale = clampf(now / start, .02f, 40);
        float turn = atan2f(after.y, after.x) - atan2f(before.y, before.x);
        float c = cosf(turn) * scale, s = sinf(turn) * scale;
        if (f->kind == SMART_ELLIPSE) {
            edit->v[1] = adjust_turn(f->v[1], c, s);
            edit->v[2] = adjust_turn(f->v[2], c, s);
        } else {
            for (int i = 0; i < f->sides; ++i)
                edit->v[i] = adjust_add(a->center, adjust_turn(adjust_delta(f->v[i], a->center), c, s));
        }
    }
    return true;
}

#endif
