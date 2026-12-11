#ifndef VX_SMART_SHAPE_H
#define VX_SMART_SHAPE_H

#include "doc/doc.h"

enum { SMART_NONE, SMART_LINE, SMART_ELLIPSE, SMART_TRIANGLE, SMART_QUAD, SMART_ARC };
enum { SMART_HOLD_MS = 480, SMART_TRACE_CAP = 384 };

typedef struct {
    int kind, sides;             // line / polygon: literal vertices
    V2 v[4];                    // ellipse: center and axes; arc: center and start radius vector
    float phase;                // polygon: start edge + fraction; arc: signed sweep in radians
} SmartFit;

typedef struct {
    bool enabled, attempted, touch, arcs;
    double moved_at;
    float unit, spacing;        // drawing units per logical pixel; sample spacing
    float hold_slop;             // movement from the last stable point that restarts the hold
    int count;
    V2 anchor, trace[SMART_TRACE_CAP];
    double trace_time[SMART_TRACE_CAP]; // touch: used to trim local motion while the finger settles
    SmartFit fit;
} SmartShape;

SmartFit smart_recognize(const V2 *points, int count, float unit);
void smart_begin(SmartShape *s, bool enabled, float unit, double now);
void smart_begin_android(SmartShape *s, bool enabled, float unit, double now, bool touch);
void smart_sample(SmartShape *s, V2 p, double now);
void smart_release(SmartShape *s, V2 p, double now); // terminal point, not another MOVE
bool smart_update(SmartShape *s, double now);  // call during a stationary hold, independent of input
bool smart_stroke(const SmartShape *s, const Stroke *from, Stroke *into); // only into->pts is owned
void smart_apply(const SmartShape *s, Stroke *st);

#endif
