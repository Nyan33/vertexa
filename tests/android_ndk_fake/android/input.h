// Test-only stand-in for the NDK's immutable AInputEvent getters. The
// native event router sees real action codes, pointer IDs, history and units.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum {
    AINPUT_EVENT_TYPE_KEY=1, AINPUT_EVENT_TYPE_MOTION=2,
    AKEY_EVENT_ACTION_UP=1, AKEYCODE_BACK=4,
    AMOTION_EVENT_ACTION_DOWN=0, AMOTION_EVENT_ACTION_UP=1,
    AMOTION_EVENT_ACTION_MOVE=2, AMOTION_EVENT_ACTION_CANCEL=3,
    AMOTION_EVENT_ACTION_POINTER_DOWN=5, AMOTION_EVENT_ACTION_POINTER_UP=6,
    AMOTION_EVENT_ACTION_MASK=0xff, AMOTION_EVENT_ACTION_POINTER_INDEX_MASK=0xff00,
    AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT=8,
    AMOTION_EVENT_TOOL_TYPE_FINGER=1, AMOTION_EVENT_TOOL_TYPE_STYLUS=2,
    AMOTION_EVENT_TOOL_TYPE_ERASER=4, AMOTION_EVENT_AXIS_PRESSURE=2,
    AMOTION_EVENT_AXIS_TILT=25
};
typedef struct { int id, tool; float x,y,pressure,tilt; } TestPointer;
typedef struct {
    int type, action, flags, count, history;
    int64_t nanos, previous_nanos[3];
    TestPointer pointer[3], previous[3][3];
} AInputEvent;

static inline int AInputEvent_getType(const AInputEvent *e) { return e->type; }
static inline int AKeyEvent_getAction(const AInputEvent *e) { return e->action; }
static inline int AKeyEvent_getKeyCode(const AInputEvent *e) { (void)e; return AKEYCODE_BACK; }
static inline int AMotionEvent_getAction(const AInputEvent *e) { return e->action; }
static inline int AMotionEvent_getFlags(const AInputEvent *e) { return e->flags; }
static inline int64_t AMotionEvent_getEventTime(const AInputEvent *e) { return e->nanos; }
static inline int64_t AMotionEvent_getHistoricalEventTime(const AInputEvent *e,size_t h) { return e->previous_nanos[h]; }
static inline size_t AMotionEvent_getPointerCount(const AInputEvent *e) { return e->count; }
static inline size_t AMotionEvent_getHistorySize(const AInputEvent *e) { return e->history; }
static inline int AMotionEvent_getPointerId(const AInputEvent *e,size_t i) { return e->pointer[i].id; }
static inline int AMotionEvent_getToolType(const AInputEvent *e,size_t i) { return e->pointer[i].tool; }
static inline float AMotionEvent_getX(const AInputEvent *e,size_t i) { return e->pointer[i].x; }
static inline float AMotionEvent_getY(const AInputEvent *e,size_t i) { return e->pointer[i].y; }
static inline float AMotionEvent_getHistoricalX(const AInputEvent *e,size_t i,size_t h) { return e->previous[h][i].x; }
static inline float AMotionEvent_getHistoricalY(const AInputEvent *e,size_t i,size_t h) { return e->previous[h][i].y; }
static inline float test_axis(TestPointer p,int axis) { return axis==AMOTION_EVENT_AXIS_PRESSURE?p.pressure:p.tilt; }
static inline float AMotionEvent_getAxisValue(const AInputEvent *e,int axis,size_t i) { return test_axis(e->pointer[i],axis); }
static inline float AMotionEvent_getHistoricalAxisValue(const AInputEvent *e,int axis,size_t i,size_t h) {
    return test_axis(e->previous[h][i],axis);
}
