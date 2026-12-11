#include "platform/android_input.h"
#include "sokol/sokol_app.h"
#include <android/input.h>
#include <android/native_activity.h>
#include <android/configuration.h>
#include <time.h>

static struct {
    PenHandler handler;
    int primary, second;
    bool native, pen, multi, candidate, nav, poisoned;
    float first_x,first_y,second_x,second_y,nav_x,nav_y,span,force;
    int64_t start;
} T={.primary=-1,.second=-1};
void plat_pen_handler(PenHandler handler) {T.handler=handler;}
bool plat_pen_in_range(void) {return T.pen;}
bool plat_pen_contact(void) {return T.native&&T.pen;}
static bool eraser;
bool plat_pen_eraser(void) {return eraser;}
float vx_android_ui_scale(void) {
    static float cached;
    static int w,h;
    int width=sapp_width(),height=sapp_height();
    if(width==w&&height==h&&cached>0)return cached;
    w=width;h=height;
    ANativeActivity *a=(ANativeActivity *)sapp_android_get_native_activity();
    AConfiguration *cfg=AConfiguration_new();
    float d=1;
    if(a&&cfg) {
        AConfiguration_fromAssetManager(cfg,a->assetManager);
        int density=AConfiguration_getDensity(cfg);
        if(density>0&&density<10000)d=(float)density/160;
    }
    if(cfg)AConfiguration_delete(cfg);
    // Input and rendering must agree on logical dp, including after a rotation.
    // Only compact split-screen windows need to shrink the controls.
    if(width<=0||height<=0)return d;
    return cached=fminf(d,fminf((float)width/320.0f,(float)height/280.0f));
}
static float x_at(const AInputEvent *e,int i,int h) {
    return h<0?AMotionEvent_getX(e,i):AMotionEvent_getHistoricalX(e,i,h);
}
static float y_at(const AInputEvent *e,int i,int h) {
    return h<0?AMotionEvent_getY(e,i):AMotionEvent_getHistoricalY(e,i,h);
}
static float axis(const AInputEvent *e,int i,int h,int a) {
    return h<0?AMotionEvent_getAxisValue(e,a,i):AMotionEvent_getHistoricalAxisValue(e,a,i,h);
}
static bool is_pen(int type) {return type==AMOTION_EVENT_TOOL_TYPE_STYLUS||type==AMOTION_EVENT_TOOL_TYPE_ERASER;}
static int pointer(const AInputEvent *e,int id) {
    for(int i=0;i<(int)AMotionEvent_getPointerCount(e);i++) if(AMotionEvent_getPointerId(e,i)==id)return i;
    return -1;
}
static int64_t monotonic_ns(void) {
    struct timespec ts;
    return clock_gettime(CLOCK_MONOTONIC,&ts)==0 ? (int64_t)ts.tv_sec*1000000000 + ts.tv_nsec : 0;
}
static PenSample sample(const AInputEvent *e,int i,int h,bool lifting,int64_t delivered) {
    float force=T.pen?axis(e,i,h,AMOTION_EVENT_AXIS_PRESSURE):1;
    if(!isfinite(force)||force<0)force=1;
    if(force==0)force=lifting?T.force:1;
    T.force=fminf(force,1);
    float tilt=T.pen?axis(e,i,h,AMOTION_EVENT_AXIS_TILT)*(180.0f/VX_PI):0;
    float s=vx_android_ui_scale();
    int64_t at=h<0?AMotionEvent_getEventTime(e):AMotionEvent_getHistoricalEventTime(e,h);
    double age=at>0&&delivered>=at?(delivered-at)/1000000.0:0;
    return (PenSample){
        .x=x_at(e,i,h)/s, .y=y_at(e,i,h)/s, .pressure=T.force, .tilt=tilt, .eraser=eraser,
        .touch=AMotionEvent_getToolType(e,i)==AMOTION_EVENT_TOOL_TYPE_FINGER, .age_ms=age,
    };
}
static void cancel_primary(void) {
    if(T.native)vx_android_drop_pen();
    else if(T.primary>=0&&!T.multi)vx_android_mouse(-1,0,0);
    T.native=false;T.pen=false;eraser=false;
}
void vx_android_cancel_input(void) {
    cancel_primary();
    T.primary=T.second=-1;T.multi=T.candidate=T.nav=T.poisoned=false;
}
static bool near(const AInputEvent *e,int p,float x,float y) {
    float s=7*vx_android_ui_scale();
    if(AMotionEvent_getToolType(e,p)!=AMOTION_EVENT_TOOL_TYPE_FINGER)return false;
    for(int h=-1;h<(int)AMotionEvent_getHistorySize(e);++h) {
        float dx=x_at(e,p,h)-x,dy=y_at(e,p,h)-y;
        if(dx*dx+dy*dy>s*s)return false;
    }
    return true;
}
static void navigation(const AInputEvent *e,int p,int q,bool begin) {
    float x1=x_at(e,p,-1),y1=y_at(e,p,-1),x2=x_at(e,q,-1),y2=y_at(e,q,-1);
    float x=(x1+x2)*.5f,y=(y1+y2)*.5f,span=fmaxf(1,hypotf(x2-x1,y2-y1));
    float s=vx_android_ui_scale();
    if(!begin)vx_android_navigate(x/s,y/s,(x-T.nav_x)/s,(y-T.nav_y)/s,span/T.span);
    T.nav_x=x;T.nav_y=y;T.span=span;
}
bool vx_android_input(const void *raw) {
    const AInputEvent *e=raw;
    if(AInputEvent_getType(e)==AINPUT_EVENT_TYPE_KEY) {
        if(AKeyEvent_getKeyCode(e)!=AKEYCODE_BACK)return false;
        if(AKeyEvent_getAction(e)==AKEY_EVENT_ACTION_UP)vx_android_back();
        return true;
    }
    if(AInputEvent_getType(e)!=AINPUT_EVENT_TYPE_MOTION)return false;
    int a=AMotionEvent_getAction(e), i=(a&AMOTION_EVENT_ACTION_POINTER_INDEX_MASK)>>AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    a&=AMOTION_EVENT_ACTION_MASK;
    if(a==AMOTION_EVENT_ACTION_CANCEL) {vx_android_cancel_input();return true;}
    if(a!=AMOTION_EVENT_ACTION_DOWN&&a!=AMOTION_EVENT_ACTION_POINTER_DOWN&&a!=AMOTION_EVENT_ACTION_MOVE&&
       a!=AMOTION_EVENT_ACTION_POINTER_UP&&a!=AMOTION_EVENT_ACTION_UP)return false;
    int count=(int)AMotionEvent_getPointerCount(e);
    if(!count||i>=count)return false;
    int id=AMotionEvent_getPointerId(e,i),type=AMotionEvent_getToolType(e,i);
    int64_t now=AMotionEvent_getEventTime(e)/1000000; // NDK nanoseconds
    int64_t delivered=monotonic_ns();
    bool canceled=(AMotionEvent_getFlags(e)&0x20)!=0; // Android 13 FLAG_CANCELED
    float s=vx_android_ui_scale();
    if(a==AMOTION_EVENT_ACTION_DOWN) {
        vx_android_cancel_input();
        T.primary=id;T.start=now;T.first_x=x_at(e,i,-1);T.first_y=y_at(e,i,-1);
        T.pen=is_pen(type);eraser=type==AMOTION_EVENT_TOOL_TYPE_ERASER;
        T.force=1;
        PenSample p=sample(e,i,-1,false,delivered);
        T.native=T.handler&&T.handler(PEN_DOWN,&p);
        if(!T.native)vx_android_mouse(1,p.x,p.y);
        return true;
    }
    if(a==AMOTION_EVENT_ACTION_POINTER_DOWN && T.pen) return true;
    if(a==AMOTION_EVENT_ACTION_POINTER_DOWN && !T.multi && is_pen(type)) {
        cancel_primary();
        T.primary=id;T.pen=true;T.poisoned=true;eraser=type==AMOTION_EVENT_TOOL_TYPE_ERASER;
        T.force=1;PenSample p=sample(e,i,-1,false,delivered);
        T.native=T.handler&&T.handler(PEN_DOWN,&p);
        if(!T.native)vx_android_mouse(1,p.x,p.y);
        return true;
    }
    int p=pointer(e,T.primary),q=pointer(e,T.second);
    if(a==AMOTION_EVENT_ACTION_POINTER_DOWN&&!T.pen) {
        if(T.multi) {T.poisoned=true;T.candidate=false;return true;}
        cancel_primary();
        T.multi=true;
        T.second=id;
        T.second_x=x_at(e,i,-1);T.second_y=y_at(e,i,-1);
        T.nav=p>=0&&count==2&&type==AMOTION_EVENT_TOOL_TYPE_FINGER&&
            AMotionEvent_getToolType(e,p)==AMOTION_EVENT_TOOL_TYPE_FINGER&&
            vx_android_stage_point(T.first_x/s,T.first_y/s)&&
            vx_android_stage_point(T.second_x/s,T.second_y/s);
        T.candidate=T.nav&&!T.poisoned&&now-T.start<=115&&near(e,p,T.first_x,T.first_y);
        if(T.nav)navigation(e,p,i,true);
        return true;
    }
    if(T.multi) {
        if(canceled||count>2||now-T.start>240||
           (p>=0&&!near(e,p,T.first_x,T.first_y))||
           (q>=0&&!near(e,q,T.second_x,T.second_y))) T.candidate=false;
        if(a==AMOTION_EVENT_ACTION_MOVE&&T.nav&&!T.candidate&&p>=0&&q>=0)navigation(e,p,q,false);
        if(a==AMOTION_EVENT_ACTION_UP) {
            bool undo=T.candidate&&T.second>=0;
            vx_android_cancel_input();
            if(undo)vx_android_undo();
        }
        return true;
    }
    if(T.primary<0||p<0)return true;
    if(a==AMOTION_EVENT_ACTION_MOVE) {
        if(!T.pen&&!near(e,p,T.first_x,T.first_y))T.poisoned=true;
        for(int h=0;h<(int)AMotionEvent_getHistorySize(e);h++) {
            PenSample v=sample(e,p,h,false,delivered);
            if(T.native)T.handler(PEN_MOVE,&v);else vx_android_mouse(0,v.x,v.y);
        }
        PenSample v=sample(e,p,-1,false,delivered);
        if(T.native)T.handler(PEN_MOVE,&v);else vx_android_mouse(0,v.x,v.y);
    }
    if((a==AMOTION_EVENT_ACTION_UP||a==AMOTION_EVENT_ACTION_POINTER_UP)&&id==T.primary) {
        if(canceled)cancel_primary();
        else {
            if(T.native) for(int h=0;h<(int)AMotionEvent_getHistorySize(e);h++) {
                PenSample v=sample(e,p,h,false,delivered);
                T.handler(PEN_MOVE,&v);
            }
            PenSample v=sample(e,p,-1,true,delivered);
            if(T.native)T.handler(PEN_UP,&v);
            else vx_android_mouse(2,v.x,v.y);
        }
        T.primary=-1;T.native=T.pen=false;eraser=false;
    }
    return true;
}
