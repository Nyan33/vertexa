// Exercise the actual Android NativeActivity input router and Stage handler.
// Only the NDK event accessors, time and unrelated desktop services are faked.
#undef NDEBUG
#include <assert.h>
#include <time.h>
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#include "../src/app/stage.c"
static int test_clock_gettime(clockid_t clock, struct timespec *t);
#define clock_gettime test_clock_gettime
#include "../src/platform/android_input.c"
#undef clock_gettime

App app;
Ui ui;
static u64 instant;
static int test_clock_gettime(clockid_t clock,struct timespec *t) {
    assert(clock==CLOCK_MONOTONIC);
    t->tv_sec=1000+instant/1000;t->tv_nsec=(instant%1000)*1000000;
    return 0;
}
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
static void route_delayed(AInputEvent e,u64 captured,u64 delivered) {
    instant=delivered;e.nanos=1000000000000LL+(int64_t)captured*1000000;e.type=AINPUT_EVENT_TYPE_MOTION;
    for(int h=0;h<e.history;h++) if(!e.previous_nanos[h]) e.previous_nanos[h]=e.nanos-(e.history-h)*8000000;
    assert(vx_android_input(&e));
}
static void route(AInputEvent e,u64 t) { route_delayed(e,t,t); }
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
    one(AMOTION_EVENT_ACTION_UP,AMOTION_EVENT_TOOL_TYPE_FINGER,x+8.9f,y-.6f,800);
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
    V2 original_tip = S.smart.fit.v[1];
    ptrdiff_t raw_points = arrlen(S.b.pts);
    one(AMOTION_EVENT_ACTION_MOVE,AMOTION_EVENT_TOOL_TYPE_FINGER,x+12,y+8,791);
    stroke_hold();
    assert(S.smart.fit.kind==SMART_LINE && S.adjust.moved && arrlen(S.b.pts)==raw_points);
    assert(S.smart.fit.v[1].x>original_tip.x && S.smart.fit.v[1].y>original_tip.y);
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
static void test_slow_travel(void) {
    reset('B');
    float x,y;sketch_line(AMOTION_EVENT_TOOL_TYPE_FINGER,&x,&y);
    // This tail moves only 8 dp in ~480 ms; it never exits the 9 dp hold
    // neighborhood. A monotonic drag is still drawing, not stationary hold.
    for(int i=1;i<=12;i++) {
        one(AMOTION_EVENT_ACTION_MOVE,AMOTION_EVENT_TOOL_TYPE_FINGER,x+8.0f*i/12,y,264+i*40);
        stroke_hold();
        assert(S.smart.fit.kind==SMART_NONE);
    }
    instant+=SMART_HOLD_MS+1;stroke_hold();assert(S.smart.fit.kind==SMART_LINE);
    one(AMOTION_EVENT_ACTION_CANCEL,AMOTION_EVENT_TOOL_TYPE_FINGER,x+8,y,instant+1);
    assert(items()==0 && commits==0);
}

static void test_delayed_move(void) {
    reset('B');
    float x,y; sketch_line(AMOTION_EVENT_TOOL_TYPE_FINGER,&x,&y);
    instant=780;stroke_hold();assert(S.smart.fit.kind==SMART_LINE);
    // The app showed a snap, but Android captured this move well before the
    // hold deadline. It belongs to the raw stroke, not post-snap adjustment.
    AInputEvent event={.action=AMOTION_EVENT_ACTION_MOVE,.count=1,
        .pointer={contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,x+30,y+22)}};
    route_delayed(event,400,810);
    assert(!smart_adjust_active(&S.adjust,&S.smart) && S.smart.fit.kind==SMART_NONE && items()==0);
    event.action=AMOTION_EVENT_ACTION_UP; route_delayed(event,417,820);
    assert(items()==1 && (st_drawing(false)->items[0].flags & ITF_LINEAR)==0);
}

static void test_delayed_events(void) {
    reset('B');
    AInputEvent event={.action=AMOTION_EVENT_ACTION_DOWN,.count=1,
        .pointer={contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,70,270)}};
    route_delayed(event,0,500);
    event.action=AMOTION_EVENT_ACTION_MOVE;event.history=3;
    int64_t epoch=1000000000000LL;
    for(int h=0;h<3;h++) {
        event.previous_nanos[h]=epoch+(25+h*25)*1000000LL;
        event.previous[h][0]=contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,72+(h+1)*20,269+h*.5f);
    }
    event.pointer[0]=contact(11,AMOTION_EVENT_TOOL_TYPE_FINGER,177,270);
    route_delayed(event,110,510);
    instant=600;stroke_hold();assert(S.smart.fit.kind==SMART_LINE && items()==0);
    event.history=0;event.action=AMOTION_EVENT_ACTION_UP;
    // The app may have painted a frame before Android delivers UP, but it
    // must not commit a hold when contact actually ended after only 180 ms.
    route_delayed(event,180,620);
    assert(items()==1 && commits==1 && !(st_drawing(false)->items[0].flags&ITF_LINEAR));
}

static void test_shape_packets(const V2 *samples,int n,int expected,char brush,float zoom) {
    reset(brush);S.z=zoom;
    one(AMOTION_EVENT_ACTION_DOWN,AMOTION_EVENT_TOOL_TYPE_FINGER,samples[0].x,samples[0].y,0);
    for(int i=1;i<n;i++)
        one(AMOTION_EVENT_ACTION_MOVE,AMOTION_EVENT_TOOL_TYPE_FINGER,samples[i].x,samples[i].y,(u64)(35*i+(i%2)*4));
    instant+=SMART_HOLD_MS+10;stroke_hold();
    assert(S.smart.fit.kind==expected && items()==0);
    one(AMOTION_EVENT_ACTION_UP,AMOTION_EVENT_TOOL_TYPE_FINGER,samples[n-1].x,samples[n-1].y,instant+11);
    assert(items()==1 && commits==1 && !!(st_drawing(false)->items[0].flags&ITF_LINEAR)==!!expected);
}

static void test_noisy_sparse_shapes(void) {
    const V2 triangle[]={{87,247},{134,159},{191,245},{90,248}};
    const V2 quad[]={{85,206},{99,162},{159,160},{186,211},{175,239},{107,243},{89,208}};
    const V2 box[]={{85,206},{93,160},{162,161},{163,226},{87,209}};
    // Sparse points along the sides, with the rounded corners capped off.
    // These aren't four exact corners and must still recover a rectangle.
    V2 rounded[]={{112,164},{149,164},{181,164},{197,180},{197,220},{181,236},
        {149,236},{112,236},{96,220},{96,180},{112,164}};
    V2 reverse[COUNT(rounded)];
    for(int i=0;i<COUNT(rounded);i++) reverse[i]=rounded[COUNT(rounded)-1-i];
    const V2 arc[]={{120,226},{122,210},{130,190},{143,180},{159,174},{175,179},{194,187},{204,201}};
    const V2 s[]={{88,221},{104,201},{124,193},{141,208},{151,232},{169,241},{181,230},{194,210}};
    for(int i=0;i<2;i++) {
        float zoom=i?2.3f:.20f;
        test_shape_packets(triangle,COUNT(triangle),SMART_TRIANGLE,'Y',zoom);
        test_shape_packets(box,COUNT(box),SMART_QUAD,'B',zoom);
        test_shape_packets(rounded,COUNT(rounded),SMART_QUAD,'B',zoom);
        test_shape_packets(reverse,COUNT(reverse),SMART_QUAD,'B',zoom);
        test_shape_packets(quad,COUNT(quad),SMART_NONE,'B',zoom); // five/six-sided freehand
        test_shape_packets(arc,COUNT(arc),SMART_ARC,'B',zoom);
        test_shape_packets(s,COUNT(s),SMART_NONE,'B',zoom);
    }
}

int main(void) {
    test_finger();
    test_slow_travel();
    test_delayed_events();
    test_delayed_move();
    test_noisy_sparse_shapes();
    test_closed_circle();
    test_move_and_cancel();
    test_pen_slop();
    reset('B');doc_free(app.doc);
    puts("PASS: native density-scaled finger batches/jitter, lift, one Undo, closed circle vs open arc, movement, pinch/palm cancel and stylus precision");
}
