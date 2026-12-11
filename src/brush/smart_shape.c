#include "brush/smart_shape.h"

enum { SAMPLES = 72 };
static float length(V2 p) { return hypotf(p.x,p.y); }
static V2 sub(V2 a,V2 b) { return v2(a.x-b.x,a.y-b.y); }
static V2 add(V2 a,V2 b) { return v2(a.x+b.x,a.y+b.y); }
static V2 mul(V2 a,float s) { return v2(a.x*s,a.y*s); }
static float dot(V2 a,V2 b) { return a.x*b.x+a.y*b.y; }
static float cross(V2 a,V2 b) { return a.x*b.y-a.y*b.x; }
static V2 mix(V2 a,V2 b,float t) { return add(a,mul(sub(b,a),t)); }
static SmartFit none(void) { return (SmartFit){0}; }

// Uniform arc-length sampling prevents the recognizer from favoring slow
// corners over a fast edge (and makes the results independent of event rate).
static void resample(const V2 *p,int n,bool close,float total,V2 *out) {
    int edges=n-1+close, at=0;
    float start=0, len=length(sub(p[1],p[0]));
    for(int i=0;i<SAMPLES;i++) {
        float target=total*i/(SAMPLES-1+close);
        while(at+1<edges && target>start+len) {
            start+=len;at++;len=length(sub(p[(at+1)%n],p[at]));
        }
        out[i]=mix(p[at],p[(at+1)%n],len>1e-7f?CLAMP((target-start)/len,0,1):0);
    }
}

static SmartFit line_fit(const V2 *p,int n,const V2 *raw,int count,float arc,float unit) {
    V2 d=sub(p[n-1],p[0]);float chord=length(d);
    if(chord<28*unit || arc>1.16f*chord) return none();
    V2 mean=v2(0,0);
    for(int i=0;i<n;i++) mean=add(mean,p[i]);
    mean=mul(mean,1.f/n);
    float xx=0,xy=0,yy=0;
    for(int i=0;i<n;i++) {
        V2 at=sub(p[i],mean);xx+=at.x*at.x;xy+=at.x*at.y;yy+=at.y*at.y;
    }
    float a=.5f*atan2f(2*xy,xx-yy);
    V2 dir=v2(cosf(a),sinf(a));
    if(dot(dir,d)<0) dir=mul(dir,-1);
    float t0=dot(sub(p[0],mean),dir),t1=dot(sub(p[n-1],mean),dir);
    float err_max=MAX(2.85f*unit,.027f*chord), err_rms=MAX(1.47f*unit,.015f*chord);
    float max_t=t0,square=0,group[6]={0};int bins[6]={0};
    for(int i=0;i<count;i++) {
        V2 at=sub(raw[i],mean);float t=dot(at,dir), err=fabsf(cross(dir,at));
        if(t < t0-err_max || t > t1+err_max || t<max_t-err_max || err>err_max) return none();
        max_t=MAX(max_t,t);
    }
    for(int i=0;i<n;i++) {
        float err=cross(dir,sub(p[i],mean));square+=err*err;
        int b=MIN(5,i*6/n);group[b]+=err;bins[b]++;
    }
    if(sqrtf(square/n)>err_rms) return none();
    // Fast jitter averages out; a shallow sustained bend does not.
    float hi=-1e9f,lo=1e9f;
    for(int j=0;j<6;j++) { float bias=group[j]/bins[j];hi=MAX(hi,bias);lo=MIN(lo,bias); }
    if(hi-lo>MAX(2.60f*unit,.023f*chord)) return none();
    return (SmartFit){.kind=SMART_LINE,.sides=2,.v={add(mean,mul(dir,t0)),add(mean,mul(dir,t1))}};
}

static int cycle(int i) { return i%SAMPLES; }
static V2 span(const V2 *p,int i) { return p[cycle(i)]; }
static bool corners(const V2 *p,int first,int last,int *out,int *count,float eps) {
    if(last-first<=1) return true;
    V2 a=span(p,first), d=sub(span(p,last),a);
    float len=length(d),far=eps;
    if(len<.002f) return false;
    int pivot=-1;V2 dir=mul(d,1/len);
    for(int i=first+1;i<last;i++) {
        V2 q=sub(span(p,i),a);
        float err=length(sub(q,mul(dir,CLAMP(dot(q,dir),0,len))));
        if(err>far) { far=err;pivot=i; }
    }
    if(pivot<0) return true;
    if(*count>=4) return false;
    out[(*count)++]=pivot;
    return corners(p,first,pivot,out,count,eps)&&corners(p,pivot,last,out,count,eps);
}

typedef struct { V2 origin, dir; } FitLine;
static FitLine edge_line(const V2 *p,int a,int b) {
    // Don't let the rounded hand-drawn corner bias either adjoining edge.
    int inset=(b-a)/6, n=b-a+1-2*inset;
    V2 mean=v2(0,0);
    for(int i=a+inset;i<=b-inset;i++) mean=add(mean,span(p,i));
    mean=mul(mean,1.f/n);
    float xx=0,xy=0,yy=0;
    for(int i=a+inset;i<=b-inset;i++) {
        V2 d=sub(span(p,i),mean);xx+=d.x*d.x;xy+=d.x*d.y;yy+=d.y*d.y;
    }
    float angle=.5f*atan2f(2*xy,xx-yy);
    return (FitLine){mean,{cosf(angle),sinf(angle)}};
}

static SmartFit poly_fit(const V2 *p) {
    float far=0;int ia=0,ib=0;
    for(int a=0;a<SAMPLES;a++) for(int b=a+1;b<SAMPLES;b++) {
        V2 d=sub(p[b],p[a]);float dist=dot(d,d);
        if(dist>far) { far=dist;ia=a;ib=b; }
    }
    int ids[5]={ia,ib}, n=2;
    if(!corners(p,ia,ib,ids,&n,.032f)||!corners(p,ib,ia+SAMPLES,ids,&n,.032f)||n<3) return none();
    for(int i=1;i<n;i++) for(int j=i;j>0&&ids[j]<ids[j-1];j--) {
        int temp=ids[j];ids[j]=ids[j-1];ids[j-1]=temp;
    }
    ids[n]=ids[0]+SAMPLES;
    V2 vertices[4],dirs[4];FitLine edges[4];
    for(int i=0;i<n;i++) {
        int a=ids[i], b=ids[i+1];
        vertices[i]=span(p,a);
        V2 v=sub(span(p,b),vertices[i]);float len=length(v);
        if(len<.12f || b-a<6) return none();
        V2 dir=dirs[i]=mul(v,1/len);
        float peak=0, rss=0, high=0, travel=0;
        for(int j=a+1;j<=b;j++) {
            V2 q=sub(span(p,j),vertices[i]);float t=dot(q,dir), off=fabsf(cross(dir,q));
            if(t<high-.035f || t>len+.035f) return none();
            high=MAX(high,t);rss+=off*off;peak=MAX(peak,off);
            travel+=length(sub(span(p,j),span(p,j-1)));
        }
        if(travel>1.10f*len||peak>.038f||sqrtf(rss/(b-a))>.019f) return none();
        edges[i]=edge_line(p,a,b);
    }
    float sign=0;
    for(int i=0;i<n;i++) {
        float turn=cross(dirs[i],dirs[(i+1)%n]);
        // Decline almost straight or pointed folds and concave or crossed shapes.
        if(fabsf(turn)<.38f || (sign && turn*sign<=0)) return none();
        sign=turn;
    }
    SmartFit fit={.kind=n==3?SMART_TRIANGLE:SMART_QUAD,.sides=n};
    for(int i=0;i<n;i++) {
        FitLine a=edges[(i+n-1)%n],b=edges[i];
        float det=cross(a.dir,b.dir);
        V2 q=vertices[i];
        if(fabsf(det)>.30f) {
            V2 x=add(a.origin,mul(a.dir,cross(sub(b.origin,a.origin),b.dir)/det));
            if(length(sub(x,q))<.055f) q=x;
        }
        fit.v[i]=q;
    }
    float closest=2;
    for(int i=0;i<n;i++) {
        V2 a=fit.v[i],d=sub(fit.v[(i+1)%n],a);
        float len2=dot(d,d);
        if(len2<.0064f) return none();
        float t=CLAMP(dot(d,sub(p[0],a))/len2,0,1);
        float diff=length(sub(add(a,mul(d,t)),p[0]));
        if(diff<closest) { closest=diff;fit.phase=fmodf(i+t,n); }
    }
    return fit;
}

static bool solve5(double m[5][6],double *x) {
    for(int i=0;i<5;i++) {
        int pivot=i;
        for(int j=i+1;j<5;j++) if(fabs(m[j][i])>fabs(m[pivot][i])) pivot=j;
        if(fabs(m[pivot][i])<1e-8) return false;
        for(int j=i;j<6;j++) { double tmp=m[i][j];m[i][j]=m[pivot][j];m[pivot][j]=tmp; }
        double norm=m[i][i];
        for(int j=i;j<6;j++) m[i][j]/=norm;
        for(int r=0;r<5;r++) if(r!=i) {
            double coeff=m[r][i];
            for(int j=i;j<6;j++) m[r][j]-=coeff*m[i][j];
        }
    }
    for(int i=0;i<5;i++) x[i]=m[i][5];
    return true;
}

static SmartFit ellipse_fit(const V2 *p) {
    V2 mean=v2(0,0);
    for(int i=0;i<SAMPLES;i++) mean=add(mean,p[i]);
    mean=mul(mean,1.f/SAMPLES);
    double m[5][6]={0}, k[5];
    for(int i=0;i<SAMPLES;i++) {
        double x=p[i].x-mean.x,y=p[i].y-mean.y;
        double v[]={x*x,x*y,y*y,x,y,1};
        for(int r=0;r<5;r++) for(int j=0;j<6;j++) m[r][j]+=v[r]*v[j];
    }
    if(!solve5(m,k)) return none();
    double a=k[0],b=k[1]*.5,c=k[2],d=k[3],e=k[4];
    double det=a*c-b*b;
    if(det<=1e-9||a<=0||c<=0) return none();
    double x=(b*e-c*d)/(2*det), y=(b*d-a*e)/(2*det), r2=1-.5*(d*x+e*y);
    double mid=(a+c)*.5, gap=hypot((a-c)*.5,b);
    if(mid<=gap || r2<=0 || fabs(x)>.16 || fabs(y)>.16) return none();
    float ra=(float)sqrt(r2/(mid+gap)),rb=(float)sqrt(r2/(mid-gap));
    if(ra<.075f||rb>.65f||rb>4.5f*ra) return none();
    float angle=(float)(atan2(2*b,a-c)*.5);
    V2 center=add(mean,v2((float)x,(float)y)), ax=v2(cosf(angle),sinf(angle)),ay=v2(-ax.y,ax.x);
    float prev=0,winding=0,travel=0,square=0;
    for(int i=0;i<=SAMPLES;i++) {
        V2 p0=sub(p[cycle(i)],center);
        float u=dot(p0,ax)/ra,v=dot(p0,ay)/rb;
        float err=fabsf(hypotf(u,v)-1);
        if(err>.155f) return none();
        float th=atan2f(v,u);
        if(i>0) {
            float step=remainderf(th-prev,2*VX_PI);
            if(fabsf(step)>.50f) return none();  // an open arc bridged by a chord
            winding+=step;travel+=fabsf(step);
        }
        if(i<SAMPLES) square+=err*err;
        prev=th;
    }
    if(fabsf(fabsf(winding)-2*VX_PI)>.21f || travel-fabsf(winding)>.34f || sqrtf(square/SAMPLES)>.066f) return none();
    if(rb/ra<1.10f) ra=rb=(ra+rb)*.5f;
    // Keep the original direction and phase so pressure travels the same way.
    V2 start=sub(p[0],center);
    float phase=atan2f(dot(start,ay)/rb,dot(start,ax)/ra);
    ax=mul(ax,ra);ay=mul(ay,rb);
    V2 u=add(mul(ax,cosf(phase)),mul(ay,sinf(phase)));
    V2 v=add(mul(ax,-sinf(phase)),mul(ay,cosf(phase)));
    if(winding<0) v=mul(v,-1);
    return (SmartFit){.kind=SMART_ELLIPSE,.v={center,u,v}};
}

SmartFit smart_recognize(const V2 *p,int n,float unit) {
    if(!p||n<2||n>SMART_TRACE_CAP||!isfinite(unit)||unit<=0) return none();
    V2 trace[SMART_TRACE_CAP];int count=0;
    for(int i=0;i<n;i++) {
        if(!isfinite(p[i].x)||!isfinite(p[i].y)) return none();
        if(!count || length(sub(p[i],trace[count-1]))>=1.45f*unit) trace[count++]=p[i];
        else if(i==n-1 && count>1) trace[count-1]=p[i];
    }
    if(count<2) return none();
    V2 lo=trace[0],hi=trace[0];float total=0;
    for(int i=0;i<count;i++) {
        lo=v2(MIN(lo.x,trace[i].x),MIN(lo.y,trace[i].y));hi=v2(MAX(hi.x,trace[i].x),MAX(hi.y,trace[i].y));
        if(i) total+=length(sub(trace[i],trace[i-1]));
    }
    V2 size=sub(hi,lo);float diag=length(size), gap=length(sub(trace[count-1],trace[0]));
    if(!isfinite(diag)||!isfinite(total)||diag<26*unit||total>4.3f*diag) return none();
    bool close=count>=12&&MIN(size.x,size.y)>=15*unit&&gap<=MAX(3.2f*unit,.095f*diag)&&total>1.65f*diag;
    V2 samples[SAMPLES];
    resample(trace,count,close,total+(close?gap:0),samples);
    if(!close) return line_fit(samples,SAMPLES,p,n,total,unit);

    V2 origin=mul(add(lo,hi),.5f);
    for(int i=0;i<SAMPLES;i++) samples[i]=mul(sub(samples[i],origin),1/diag);
    SmartFit fit=poly_fit(samples);
    if(!fit.kind) fit=ellipse_fit(samples);
    if(!fit.kind) return fit;
    int points=fit.kind==SMART_ELLIPSE?3:fit.sides;
    for(int i=0;i<points;i++) fit.v[i]=mul(fit.v[i],diag);
    if(fit.kind==SMART_ELLIPSE) fit.v[0]=add(fit.v[0],origin);
    else for(int i=0;i<points;i++) fit.v[i]=add(fit.v[i],origin);
    return fit;
}

void smart_begin(SmartShape *s,bool enabled,float unit,double now) {
    s->enabled=enabled&&unit>0&&isfinite(unit);
    s->attempted=false;s->count=0;s->fit.kind=SMART_NONE;
    s->unit=unit;s->spacing=s->hold_slop=2.15f*unit;s->moved_at=now;
}

void smart_sample(SmartShape *s,V2 p,double now) {
    if(!s->enabled||!isfinite(p.x)||!isfinite(p.y)) return;
    if(s->count&&length(sub(p,s->anchor))<s->hold_slop) return; // quiet sensor jitter
    s->anchor=p;s->moved_at=now;s->attempted=false;s->fit.kind=SMART_NONE;
    if(s->count==SMART_TRACE_CAP) {
        for(int j=1;j<s->count/2;j++) s->trace[j]=s->trace[j*2];
        s->count/=2;s->spacing*=1.53f;
    }
    if(!s->count||length(sub(p,s->trace[s->count-1]))>=s->spacing) s->trace[s->count++]=p;
}

bool smart_update(SmartShape *s,double now) {
    if(!s->enabled||s->attempted||s->count<2||now-s->moved_at<SMART_HOLD_MS) return false;
    s->attempted=true;
    V2 end=s->trace[s->count-1];s->trace[s->count-1]=s->anchor;
    s->fit=smart_recognize(s->trace,s->count,s->unit);
    s->trace[s->count-1]=end;
    return s->fit.kind!=SMART_NONE;
}

static V2 oval(SmartFit fit,float a) { return add(fit.v[0],add(mul(fit.v[1],cosf(a)),mul(fit.v[2],sinf(a)))); }

bool smart_stroke(const SmartShape *s,const Stroke *from,Stroke *into) {
    if(!s->enabled||!s->fit.kind||arrlen(from->pts)<2||from->erase) return false;
    SmartFit f=s->fit;bool close=f.kind!=SMART_LINE;
    V2 path[124];int n=0;
    if(f.kind==SMART_ELLIPSE) {
        for(int i=0;i<SAMPLES;i++) path[n++]=oval(f,2*VX_PI*i/SAMPLES);
    } else {
        int begin=close?(int)f.phase:0;
        float phase=close?f.phase-begin:0;
        for(int i=0;i<(close?f.sides+1:1);i++) {
            int k=(i+begin)%f.sides;
            V2 a=f.v[k],b=f.v[(k+1)%f.sides];
            float t0=i==0?phase:0, t1=close&&i==f.sides?phase:1;
            if(t1-t0<.0001f) continue;
            int steps=(int)CLAMP(length(sub(b,a))*(t1-t0)/(4*s->unit),5,24);
            for(int j=0;j<steps;j++) path[n++]=mix(a,b,lerpf(t0,t1,j/(float)steps));
        }
        if(!close) path[n++]=f.v[1];
    }
    float dst=0,src=0,dist=0,sd=0;
    for(int i=1;i<n;i++) dst+=length(sub(path[i],path[i-1]));
    if(close) dst+=length(sub(path[n-1],path[0]));
    const SPt *q=from->pts;int count=(int)arrlen(q),at=0;
    for(int i=1;i<count;i++) src+=hypotf(q[i].x-q[i-1].x,q[i].y-q[i-1].y);
    float seg=hypotf(q[1].x-q[0].x,q[1].y-q[0].y);
    *into=*from;
    into->pts=NULL;
    into->flags=(from->flags&~ITF_CLOSED)|ITF_LINEAR|(close?ITF_CLOSED:0);
    for(int i=0;i<n;i++) {
        if(i) dist+=length(sub(path[i],path[i-1]));
        float target=dst>0?src*(dist/dst):0;
        while(at+2<count&&target>sd+seg) {
            sd+=seg;at++;seg=hypotf(q[at+1].x-q[at].x,q[at+1].y-q[at].y);
        }
        float t=seg>1e-7f?CLAMP((target-sd)/seg,0,1):0;
        arrput(into->pts,((SPt){path[i].x,path[i].y,lerpf(q[at].r,q[at+1].r,t)}));
    }
    stroke_bounds(into);
    return true;
}

void smart_apply(const SmartShape *s,Stroke *st) {
    Stroke fit;
    if(smart_stroke(s,st,&fit)) { arrfree(st->pts);*st=fit; }
}
