#undef NDEBUG
#include <assert.h>
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#include "brush/smart_shape.h"
#include "brush/brush.h"

static float randunit(unsigned *seed) {
    *seed=*seed*1664525u+1013904223u;
    return (int)(*seed>>16)/32767.5f-1;
}
static void expect(int id,const V2 *p,int n,float unit) {
    SmartFit f=smart_recognize(p,n,unit);
    if(f.kind!=id) fprintf(stderr,"shape class %d (expected %d, n=%d, scale=%.2f)\n",f.kind,id,n,unit);
    assert(f.kind==id);
}
static V2 pose(float x,float y,float a,float z) {
    return mat_ap(mat_mul(mat_tr(405.f,-33.5f),mat_mul(mat_rot(a),mat_scale(z,z))),v2(x,y));
}
static void traced(void) {
    V2 p[180];
    const V2 triangle[]={{0,0},{88,9},{35,70}};
    const V2 quad[]={{0,0},{100,3},{95,65},{-4,56}};
    const float scales[]={.44f,1,2.6f};
    const int counts[]={25,83,151};
    for(int k=0;k<3;k++) for(int spin=0;spin<4;spin++) for(int direction=0;direction<2;direction++) {
        unsigned seed=5+k*77+spin;
        float z=scales[k],a=spin*.48f;int n=counts[(k+spin)%3];
        for(int i=0;i<n;i++) {
            float t=powf(i/(n-1.f),1.85f);
            if(direction) t=1-t;
            p[i]=pose(110*t,randunit(&seed)*.72f,a,z);
        }
        expect(SMART_LINE,p,n,z);
        for(int ellipse=0;ellipse<3;ellipse++) {
            for(int i=0;i<n;i++) {
                float t=powf(i/(n-1.f),1.47f);
                if(direction) t=1-t;
                float phi=.27f+t*(2*VX_PI-.076f),jitter=1+randunit(&seed)*.018f;
                p[i]=pose(50*cosf(phi)*jitter,(ellipse==0?49:ellipse==1?33:19)*sinf(phi)*jitter,a,z);
            }
            expect(SMART_ELLIPSE,p,n,z);
        }
        for(int sides=3;sides<=4;sides++) {
            const V2 *v=sides==3?triangle:quad;
            int at=0;
            // Deliberately dwell at the start of each straight edge, uneven sensing.
            for(int side=0;side<sides;side++) {
                int i=direction?(sides-side)%sides:side,j=direction?(sides+i-1)%sides:(i+1)%sides;
                int steps=8+side*(k+1)*3;
                for(int q=0;q<steps;q++) {
                    float t=powf((float)q/steps,1.7f);
                    p[at++]=pose(lerpf(v[i].x,v[j].x,t)+randunit(&seed)*.5f,
                                 lerpf(v[i].y,v[j].y,t)+randunit(&seed)*.5f,a,z);
                }
            }
            // End a few pixels before the start.
            int before=direction?1:sides-1;
            p[at++]=pose(v[0].x*.96f+v[before].x*.04f,v[0].y*.96f+v[before].y*.04f,a,z);
            expect(sides==3?SMART_TRIANGLE:SMART_QUAD,p,at,z);
        }
    }
}
static void shaky_lines(void) {
    V2 p[180];
    for(int a=0;a<8;a++) {
        unsigned seed=108+a;
        for(int i=0;i<151;i++) {
            float x=i*.5f;
            p[i]=pose(x,1.65f*sinf(.33f*x)+randunit(&seed)*.45f,a*.47f,1);
        }
        expect(SMART_LINE,p,151,1);
        for(int i=0;i<151;i++) {
            float x=i*.5f;
            p[i]=pose(x,3.8f*sinf(.33f*x)+randunit(&seed)*.45f,a*.47f,1);
        }
        expect(SMART_NONE,p,151,1);
    }
}
static void rejected(void) {
    V2 p[180];
    for(int i=0;i<150;i++) {
        float t=i/149.f,a=t*2*VX_PI;
        // An open arc, sinusoid, double winding, spiral, figure-eight, squiggle, self-crossing star.
        p[i]=v2(54*cosf(a*.78f),30*sinf(a*.78f));
    }
    expect(SMART_NONE,p,150,1);
    for(int i=0;i<150;i++) p[i]=v2(i*.8f,9*sinf(i*.09f));
    expect(SMART_NONE,p,150,1);
    for(int i=0;i<150;i++) { float a=i/149.f*4*VX_PI;p[i]=v2(50*cosf(a),22*sinf(a)); }
    expect(SMART_NONE,p,150,1);
    for(int i=0;i<150;i++) { float a=i/149.f*4*VX_PI,r=19+i*.25f;p[i]=v2(r*cosf(a),r*sinf(a)); }
    expect(SMART_NONE,p,150,1);
    for(int i=0;i<150;i++) { float a=i/149.f*2*VX_PI;p[i]=v2(60*sinf(a),45*sinf(a)*cosf(a)); }
    expect(SMART_NONE,p,150,1);
    for(int i=0;i<150;i++) { float a=i/149.f*2*VX_PI,r=43+15*cosf(5*a);p[i]=v2(r*cosf(a),r*sinf(a)); }
    expect(SMART_NONE,p,150,1);
    const V2 bowtie[]={{0,0},{80,80},{0,80},{80,0},{0,0}};
    int n=0;
    for(int k=0;k<4;k++) for(int i=0;i<12;i++)
        p[n++]=v2(lerpf(bowtie[k].x,bowtie[k+1].x,i/12.f),lerpf(bowtie[k].y,bowtie[k+1].y,i/12.f));
    p[n++]=bowtie[4];expect(SMART_NONE,p,n,1);
    const V2 hook[]={{0,0},{24,0},{25,7},{26,0},{60,0}};
    expect(SMART_NONE,hook,5,1);
    const V2 reverse[]={{0,0},{50,0},{17,0},{80,0}};
    expect(SMART_NONE,reverse,4,1);
    const V2 tap[]={{0,0},{8,1},{12,-1}};
    expect(SMART_NONE,tap,3,1);
    const V2 ambiguous[]={{0,0},{80,0},{81,70},{43,47},{0,65},{0,0}};
    n=0;
    for(int k=0;k<5;k++) for(int i=0;i<12;i++)
        p[n++]=v2(lerpf(ambiguous[k].x,ambiguous[k+1].x,i/12.f),lerpf(ambiguous[k].y,ambiguous[k+1].y,i/12.f));
    p[n++]=ambiguous[5];expect(SMART_NONE,p,n,1);
}
static void hold(void) {
    SmartShape q;Builder b;
    BrushOpts o={.size=20,.pressure=true,.curve={2,{0,1},{.12f,1}},.color=hex(0x532071),.unit=1,.tip=TIP_OVAL,.aspect=.43f};
    for(int enabled=0;enabled<=1;enabled++) {
        smart_begin(&q,enabled,1,120);
        bb_begin(&b,o);
        for(int j=0;j<=16;j++) {
            V2 p=v2(5+6*j,35+sinf(j*.4f)*.8f);
            smart_sample(&q,p,120+10*j);
            bb_add(&b,p.x,p.y,.1f+.055f*j,0);
        }
        assert(!smart_update(&q,759));
        smart_sample(&q,v2(101.6f,35.8f),760); // jitter, should not restart wait
        assert(smart_update(&q,760)==enabled);
        Stroke live,snap,st;
        bb_live(&b,&live);
        assert(smart_stroke(&q,&live,&snap)==enabled);
        if(enabled) {
            assert((snap.flags&ITF_LINEAR)&&!(snap.flags&ITF_CLOSED));
            assert(snap.color==o.color&&snap.aspect==o.aspect && arrlast(snap.pts).r>3*snap.pts[0].r);
            for(int p=1;p<arrlen(snap.pts);p++) assert(fabsf((snap.pts[p].y-snap.pts[0].y) -
                (snap.pts[p].x-snap.pts[0].x)*(arrlast(snap.pts).y-snap.pts[0].y)/(arrlast(snap.pts).x-snap.pts[0].x))<.001f);
            arrfree(snap.pts);
        }
        st=bb_finish(&b);smart_apply(&q,&st);
        assert(!!(st.flags&ITF_LINEAR)==enabled);
        smart_sample(&q,v2(109,47),775);
        assert(!q.fit.kind&&!smart_update(&q,900));
        item_free(&st);
    }
    smart_begin(&q,true,1,0);smart_sample(&q,v2(0,0),0);assert(!smart_update(&q,1000)); // stationary tap
}
int main(void) {
    traced();shaky_lines();rejected();hold();
    puts("PASS: conservative Smart Shape classification, geometry, jitter, pressure and timed hold");
    return 0;
}
