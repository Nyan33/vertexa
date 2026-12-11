// Exercise the actual Android NativeActivity input router and Stage handler.
// Only the NDK event accessors, time and unrelated desktop services are faked.
#undef NDEBUG
#include <assert.h>
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#include "../src/app/stage.c"
#include "../src/platform/android_input.c"

App app;
Ui ui;
static u64 instant;
static int commits,undos;
uint64_t stm_now(void) { return instant; }
double stm_ms(uint64_t t) { return (double)t; }
bool app_modal(void) { return false; }
void app_commit(void) { commits++; hist_commit(app.doc); }
void app_play(bool on) { app.playing=on; }
bool app_tool_paints(char t) { return t=='B'||t=='Y'||t=='E'; }
int texture_bitmap(const char *n) { (void)n; return 0; }
int tipimg_bitmap(const char *n) { (void)n; return 0; }
UiId ui_id(const char *s) { (void)s; return 1; }
bool plat_pen_logging(void) { return false; }
void plat_pen_log(const char *fmt,...) { (void)fmt; }
int sapp_width(void) { return 480; }
int sapp_height(void) { return 960; }
const void *sapp_android_get_native_activity(void) { static ANativeActivity a;return &a; }
void vx_android_mouse(int a,float x,float y) { (void)a;(void)x;(void)y;assert(!"claimed canvas input unexpectedly fell back to mouse"); }
void vx_android_back(void) { assert(!"unexpected Back in touch fixture"); }
void vx_android_undo(void) { undos++; }

static void reset(int tool) {
    vx_android_cancel_input();
    hist_clear();
    if (app.doc) doc_free(app.doc);
    memset(&app,0,sizeof(app)); memset(&ui,0,sizeof(ui));
    app.doc=doc_new(); app.smart_shape=true;
    app.tool=(char)tool; app.brush_size=app.eraser_size=10;
    app.brush_opacity=100; app.alpha=1; app.fill=hex(0x171717);
    app.brush_smooth=8; app.brush_pressure=true; app.curve=(Curve){2,{0,1},{0,1}};
    S.r=rect(22,54,300,540); S.z=.55f; S.ox=0;S.oy=0;
    instant=0; commits=undos=0;
    plat_pen_handler(pen_input);
}

static TestPointer contact(int id,int type,float x,float y) {
    const float d=1.5f;
    return (TestPointer){id,type,x*d,y*d,.8f,0};
}
static void route(AInputEvent e,u64 t) {
    instant=t;e.nanos=(int64_t)t*1000000;e.type=AINPUT_EVENT_TYPE_MOTION;
    assert(vx_android_input(&e));
}
static void one(int action,int tool,float x,float y,u64 t) {
    route((AInputEvent){.action=action,.count=1,.pointer={contact(11,tool,x,y)}},t);
}
static int items(void) {
    const Drawing *dr=st_drawing(false);
    return dr?(int)arrlen(dr->items):0;
}
static void sketch_line(int tool,float *end_x,float *end_y) {
    one(AMOTION_EVENT_ACTION_DOWN,tool,85,210,0);
    for(int i=1;i<=24;i++) {
        *end_x=85+5.5f*i;
        *end_y=210+1.25f*sinf(i*.49f);
        one(AMOTION_EVENT_ACTION_MOVE,tool,*end_x,*end_y,i*11);
    }
}
static void finger_wobble(float x,float y) {
    for(int i=0;i<7;i++) {
        AInputEvent e={.action=AMOTION_EVENT_ACTION_MOVE,.count=1,.history=2,
            .pointer={contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,x+3.4f*(i%2?1:-1),y+.9f)},
            .previous={{contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,x+1.7f,y+.7f)},
                       {contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,x-2.6f,y-.5f)}}};
        route(e,310+i*78);
    }
}
static void test_finger(void) {
    reset('B');
    float x,y; sketch_line(AMOTION_EVENT_TOOL_TYPE_FINGER,&x,&y);
    finger_wobble(x,y);
    stroke_hold();
    assert(S.smart.fit.kind==SMART_LINE && items()==0 && commits==0);
    Stroke live,snap;bb_live(&S.b,&live);
    assert(smart_stroke(&S.smart,&live,&snap) && (snap.flags&ITF_LINEAR));
    arrfree(snap.pts);
    // Lifting rolls the touch centroid another few dp. It isn't a fresh drag.
    one(AMOTION_EVENT_ACTION_UP,AMOTION_EVENT_TOOL_TYPE_FINGER,x+3.9f,y-.6f,800);
    assert(!stage_pen_active() && items()==1 && commits==1 && undos==0);
    assert(st_drawing(false)->items[0].flags&ITF_LINEAR);
    app.doc=hist_undo(app.doc);
    assert(app.doc && items()==0 && !hist_undo(app.doc));
}
static void test_closed_circle(void) {
    for (int closed=0;closed<=1;closed++) {
        reset('B');
        const float cx=145,cy=230,r=closed?13:32;
        float x=cx+r,y=cy;
        one(AMOTION_EVENT_ACTION_DOWN,AMOTION_EVENT_TOOL_TYPE_FINGER,x,y,0);
        for (int i=1;i<=36;i++) {
            float angle=(closed?2.f:1.75f)*VX_PI*i/36;
            x=cx+r*cosf(angle); y=cy+r*sinf(angle);
            one(AMOTION_EVENT_ACTION_MOVE,AMOTION_EVENT_TOOL_TYPE_FINGER,x,y,i*14);
        }
        instant+=SMART_HOLD_MS+1;stroke_hold();
        assert(S.smart.fit.kind==(closed?SMART_ELLIPSE:SMART_NONE));
        if (closed) {
            // Android can report a rejected palm as a FLAG_CANCELED UP.
            route((AInputEvent){.action=AMOTION_EVENT_ACTION_UP,.flags=0x20,.count=1,
                .pointer={contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,x,y)}},instant+1);
            assert(!stage_pen_active() && items()==0 && commits==0);
        } else one(AMOTION_EVENT_ACTION_CANCEL,AMOTION_EVENT_TOOL_TYPE_FINGER,x,y,instant+1);
    }
}

static void test_move_and_cancel(void) {
    reset('B');
    float x,y; sketch_line(AMOTION_EVENT_TOOL_TYPE_FINGER,&x,&y);
    instant=780;stroke_hold();assert(S.smart.fit.kind==SMART_LINE);
    one(AMOTION_EVENT_ACTION_MOVE,AMOTION_EVENT_TOOL_TYPE_FINGER,x+12,y+8,791);
    stroke_hold();assert(S.smart.fit.kind==SMART_NONE);
    route((AInputEvent){.action=AMOTION_EVENT_ACTION_POINTER_DOWN|(1<<8),.count=2,
        .pointer={contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,x+12,y+8),
                  contact(44,AMOTION_EVENT_TOOL_TYPE_FINGER,x-30,y)}},800);
    instant=1570;stroke_hold();assert(!stage_pen_active() && items()==0 && commits==0);
    one(AMOTION_EVENT_ACTION_CANCEL,AMOTION_EVENT_TOOL_TYPE_FINGER,x,y,1571);
    assert(!S.smart.enabled && items()==0 && commits==0 && undos==0);
}
static void test_pen_slop(void) {
    reset('B');
    float x,y;sketch_line(AMOTION_EVENT_TOOL_TYPE_STYLUS,&x,&y);
    one(AMOTION_EVENT_ACTION_MOVE,AMOTION_EVENT_TOOL_TYPE_STYLUS,x+3.3f,y,720);
    instant=771;stroke_hold();
    assert(S.smart.fit.kind==SMART_NONE); // pen keeps tighter positional tolerances
    one(AMOTION_EVENT_ACTION_CANCEL,AMOTION_EVENT_TOOL_TYPE_STYLUS,x,y,780);
    assert(!stage_pen_active() && items()==0 && commits==0);
}
int main(void) {
    test_finger();
    test_closed_circle();
    test_move_and_cancel();
    test_pen_slop();
    reset('B');doc_free(app.doc);
    puts("PASS: native density-scaled finger batches/jitter, lift, one Undo, closed circle vs open arc, movement, pinch/palm cancel and stylus precision");
}
