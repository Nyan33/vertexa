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

static SmartFit line_fit(const V2 *p,int n,const V2 *raw,int count,float arc,float unit,bool touch) {
    V2 d=sub(p[n-1],p[0]);float chord=length(d);
    if(chord<(touch?22:28)*unit || arc>1.16f*chord) return none();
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
    float err_max=MAX((touch?4.1f:2.85f)*unit,.027f*chord);
    float err_rms=MAX((touch?2.10f:1.47f)*unit,.015f*chord);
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
    if(hi-lo>MAX((touch?3.5f:2.60f)*unit,.023f*chord)) return none();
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

static void sort_knots(int *ids,int n) {
    for(int i=1;i<n;i++) for(int j=i;j>0&&ids[j]<ids[j-1];j--) {
        int temp=ids[j];ids[j]=ids[j-1];ids[j-1]=temp;
    }
}

static SmartFit polygon_at(const V2 *p,int ids[5],int n,bool touch,float *error) {
    ids[n]=ids[0]+SAMPLES;
    V2 vertices[4],dirs[4];FitLine edges[4];
    float quality=0;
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
        if(travel>1.10f*len||peak>(touch?.049f:.038f)||sqrtf(rss/(b-a))>(touch?.024f:.019f)) return none();
        quality+=rss/(b-a);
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
    if(error) *error=quality/n;
    return fit;
}

// The farthest-pair/RDP shortcut can pick the wrong break at an unevenly
// spaced or rounded fingertip corner. Try a few plausible turning peaks
// instead, then enforce the same straight-edge, non-backtracking and
// convexity checks. At most 56 triangles and 70 quads per held stroke.
static SmartFit search_polygon(const V2 *p) {
    enum { CANDIDATES=8 };
    int peaks[CANDIDATES], count=0;
    float angle[SAMPLES];
    for(int i=0;i<SAMPLES;i++) {
        V2 at=p[i], a=sub(at,span(p,i+SAMPLES-5)),b=sub(span(p,i+5),at);
        angle[i]=fabsf(atan2f(cross(a,b),dot(a,b)));
    }
    while(count<CANDIDATES) {
        int best=-1;float highest=.56f;
        for(int i=0;i<SAMPLES;i++) if(angle[i]>highest) {best=i;highest=angle[i];}
        if(best<0) break;
        peaks[count++]=best;
        for(int i=-5;i<=5;i++) angle[cycle(best+i+SAMPLES)]=0;
    }
    sort_knots(peaks,count);
    SmartFit best=none();
    float error=INFINITY;
    for(int i=0;i<count-2;i++) for(int j=i+1;j<count-1;j++) for(int k=j+1;k<count;k++) {
        int ids[5]={peaks[i],peaks[j],peaks[k]};
        float rss;
        SmartFit fit=polygon_at(p,ids,3,true,&rss);
        if(fit.kind&&rss<error) {best=fit;error=rss;}
        for(int l=k+1;l<count;l++) {
            ids[3]=peaks[l];
            fit=polygon_at(p,ids,4,true,&rss);
            if(fit.kind&&rss+.000065f<error) {best=fit;error=rss+.000065f;}
        }
    }
    return best;
}

// Rounded rectangular corners may be unobserved between two coarse
// samples. An oriented rectangle can still be recovered if all four sides
// have sustained straight support, not just some points at their centers.
// Try fixed angle increments to avoid a dependence on sampling density.
static SmartFit rounded_rectangle(const V2 *p) {
    SmartFit best=none();
    float best_error=.029f*.029f;
    for(int k=0;k<30;k++) {
        float a=k*VX_PI/60;
        V2 x=v2(cosf(a),sinf(a)),y=v2(-x.y,x.x),local[SAMPLES];
        V2 lo=v2(2,2),hi=v2(-2,-2);
        for(int i=0;i<SAMPLES;i++) {
            V2 q=local[i]=v2(dot(x,p[i]),dot(y,p[i]));
            lo=v2(MIN(lo.x,q.x),MIN(lo.y,q.y));hi=v2(MAX(hi.x,q.x),MAX(hi.y,q.y));
        }
        V2 size=sub(hi,lo);
        if(MIN(size.x,size.y)<.13f) continue;
        float square=0,peak=0, support_min[4]={2,2,2,2}, support_max[4]={-2,-2,-2,-2}, area=0,travel=0;
        for(int i=0;i<SAMPLES;i++) {
            V2 q=local[i],last=local[(i+SAMPLES-1)%SAMPLES];
            float dist[4]={q.y-lo.y,hi.x-q.x,hi.y-q.y,q.x-lo.x};
            int side=0;
            for(int j=1;j<4;j++) if(dist[j]<dist[side]) side=j;
            float e=dist[side];square+=e*e;peak=MAX(peak,e);
            if(e<.022f) {
                float v=side%2?(q.y-lo.y)/size.y:(q.x-lo.x)/size.x;
                support_min[side]=MIN(support_min[side],v);
                support_max[side]=MAX(support_max[side],v);
            }
            area+=cross(last,q);travel+=length(sub(last,q));
        }
        float error=square/SAMPLES;
        if(error>=best_error||peak>.073f||fabsf(area)<1.50f*size.x*size.y) continue;
        float perim=2*(size.x+size.y);
        if(travel<.82f*perim||travel>1.10f*perim) continue;
        bool all_sides=true;
        for(int j=0;j<4;j++) if(support_max[j]-support_min[j]<.32f) all_sides=false;
        if(!all_sides) continue;
        SmartFit fit={.kind=SMART_QUAD,.sides=4};
        V2 corners[4]={{lo.x,lo.y},{hi.x,lo.y},{hi.x,hi.y},{lo.x,hi.y}};
        float nearest=2;
        for(int i=0;i<4;i++) {
            int u=area>0?i:(4-i)%4,v=area>0?(i+1)%4:(3-i);
            fit.v[i]=add(mul(x,corners[u].x),mul(y,corners[u].y));
            V2 edge=sub(corners[v],corners[u]);
            float t=CLAMP(dot(edge,sub(local[0],corners[u]))/dot(edge,edge),0,1);
            float d=length(sub(local[0],add(corners[u],mul(edge,t))));
            if(d<nearest) {nearest=d;fit.phase=fmodf(i+t,4);}
        }
        best=fit;best_error=error;
    }
    return best;
}

static SmartFit poly_fit(const V2 *p,bool touch) {
    float far=0;int ia=0,ib=0;
    for(int a=0;a<SAMPLES;a++) for(int b=a+1;b<SAMPLES;b++) {
        V2 d=sub(p[b],p[a]);float dist=dot(d,d);
        if(dist>far) { far=dist;ia=a;ib=b; }
    }
    int ids[5]={ia,ib}, n=2;
    float edge_tol=touch?.041f:.032f;
    if(corners(p,ia,ib,ids,&n,edge_tol)&&corners(p,ib,ia+SAMPLES,ids,&n,edge_tol)&&n>=3) {
        sort_knots(ids,n);
        SmartFit fit=polygon_at(p,ids,n,touch,NULL);
        if(fit.kind) return fit;
    }
    if(!touch) return none();
    SmartFit fit=search_polygon(p);
    return fit.kind?fit:rounded_rectangle(p);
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

static SmartFit ellipse_fit(const V2 *p,bool touch) {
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
        if(err>(touch?.19f:.155f)) return none();
        float th=atan2f(v,u);
        if(i>0) {
            float step=remainderf(th-prev,2*VX_PI);
            if(fabsf(step)>.50f) return none();  // an open arc bridged by a chord
            winding+=step;travel+=fabsf(step);
        }
        if(i<SAMPLES) square+=err*err;
        prev=th;
    }
    if(fabsf(fabsf(winding)-2*VX_PI)>.21f || travel-fabsf(winding)>.34f || sqrtf(square/SAMPLES)>(touch?.084f:.066f)) return none();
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

// Circle least-squares on arc-length samples. Require a coherent monotonic
// sweep, appreciable curvature, and low radial residual. In particular an
// almost-closed oval is not an arc, and a line is always tested before this.
static SmartFit arc_fit(const V2 *p,int n,float unit) {
    V2 mean=v2(0,0);
    for(int i=0;i<n;i++) mean=add(mean,p[i]);
    mean=mul(mean,1.f/n);
    float span=length(sub(p[n-1],p[0]));
    if(span<15*unit) return none();
    float xx=0,xy=0,yy=0,xq=0,yq=0,sum=0;
    for(int i=0;i<n;i++) {
        V2 at=mul(sub(p[i],mean),1/span);
        float q=dot(at,at);
        xx+=at.x*at.x;xy+=at.x*at.y;yy+=at.y*at.y;xq+=at.x*q;yq+=at.y*q;sum+=q;
    }
    float det=xx*yy-xy*xy;
    if(det<=.006f) return none();
    V2 center=v2(.5f*(yy*xq-xy*yq)/det,.5f*(xx*yq-xy*xq)/det);
    float r=span*sqrtf(sum/n+dot(center,center));
    center=add(mean,mul(center,span));
    if(r<9*unit||r>2.2f*span) return none();

    V2 first=sub(p[0],center),last=first;
    float sweep=0,hops=0,square=0;
    for(int i=0;i<n;i++) {
        V2 d=sub(p[i],center);
        float err=fabsf(length(d)-r);
        if(err>MAX(2.5f*unit,.080f*r)) return none();
        square+=err*err;
        float turn=i?atan2f(cross(last,d),dot(last,d)):0;
        if(fabsf(turn)>.43f) return none();
        sweep+=turn;hops+=fabsf(turn);last=d;
    }
    float angle=fabsf(sweep);
    if(angle<.85f||angle>4.9f||hops-angle>.19f||sqrtf(square/n)>MAX(1.25f*unit,.038f*r)) return none();
    // Reject shallow bends that would otherwise be made conspicuously round.
    if(r*(1-cosf(angle*.5f))<5*unit) return none();
    return (SmartFit){.kind=SMART_ARC,.v={center,mul(first,r/length(first))},.phase=sweep};
}

static SmartFit recognize(const V2 *p,int n,float unit,bool touch,bool arcs) {
    if(!p||n<2||n>SMART_TRACE_CAP||!isfinite(unit)||unit<=0) return none();
    V2 trace[SMART_TRACE_CAP];int count=0;
    for(int i=0;i<n;i++) {
        if(!isfinite(p[i].x)||!isfinite(p[i].y)) return none();
        if(!count || length(sub(p[i],trace[count-1]))>=(touch?1.12f:1.45f)*unit) trace[count++]=p[i];
        else if(i==n-1 && count>1) trace[count-1]=p[i];
    }
    if(count<2) return none();
    V2 lo=trace[0],hi=trace[0];float total=0;
    for(int i=0;i<count;i++) {
        lo=v2(MIN(lo.x,trace[i].x),MIN(lo.y,trace[i].y));hi=v2(MAX(hi.x,trace[i].x),MAX(hi.y,trace[i].y));
        if(i) total+=length(sub(trace[i],trace[i-1]));
    }
    V2 size=sub(hi,lo);float diag=length(size), gap=length(sub(trace[count-1],trace[0]));
    if(!isfinite(diag)||!isfinite(total)||diag<(touch?21:26)*unit||total>4.3f*diag) return none();
    // A fast fingertip polygon may have only four to seven real points.
    // Closed fits still need spatial extent, area, turns and a short gap.
    float close_gap=touch?MIN(13*unit,MAX(5.5f*unit,.13f*diag)):MAX(3.2f*unit,.095f*diag);
    bool close=count>=(touch?4:12)&&MIN(size.x,size.y)>=(touch?12:15)*unit&&gap<=close_gap&&total>1.65f*diag;
    V2 samples[SAMPLES];
    resample(trace,count,close,total+(close?gap:0),samples);
    if(!close) {
        SmartFit line=line_fit(samples,SAMPLES,p,n,total,unit,touch);
        return (line.kind||!arcs||count<6)?line:arc_fit(samples,SAMPLES,unit);
    }

    V2 origin=mul(add(lo,hi),.5f);
    for(int i=0;i<SAMPLES;i++) samples[i]=mul(sub(samples[i],origin),1/diag);
    SmartFit fit=poly_fit(samples,touch);
    if(!fit.kind && count>=(touch?8:12)) fit=ellipse_fit(samples,touch);
    if(!fit.kind) return fit;
    int points=fit.kind==SMART_ELLIPSE?3:fit.sides;
    for(int i=0;i<points;i++) fit.v[i]=mul(fit.v[i],diag);
    if(fit.kind==SMART_ELLIPSE) fit.v[0]=add(fit.v[0],origin);
    else for(int i=0;i<points;i++) fit.v[i]=add(fit.v[i],origin);
    return fit;
}

SmartFit smart_recognize(const V2 *p,int n,float unit) {
    return recognize(p,n,unit,false,false);
}

void smart_begin(SmartShape *s,bool enabled,float unit,double now) {
    s->enabled=enabled&&unit>0&&isfinite(unit);
    s->touch=s->arcs=false;
    s->attempted=false;s->count=0;s->fit.kind=SMART_NONE;
    s->unit=unit;s->spacing=s->hold_slop=2.15f*unit;s->moved_at=now;
}

void smart_begin_android(SmartShape *s,bool enabled,float unit,double now,bool touch) {
    smart_begin(s,enabled,unit,now);
    s->touch=touch;s->arcs=true;
    if(touch) {
        s->spacing=1.20f*unit;    // retain small corners even while the hold timer is tolerant
        s->hold_slop=9.0f*unit;   // bounds drift of a fingertip over the settling interval
    }
}

// Differentiate a very slow deliberate drag from wobble in the hold
// neighborhood. Require several coherent samples over time, not one jump.
// Opposing motion from the rolling contact patch contributes travel, not
// displacement, so it does not possess a persistent direction.
static bool touch_directed_tail(const SmartShape *s) {
    int last=s->count-1, first=last;
    double end=s->trace_time[last];
    while(first>0&&end-s->trace_time[first-1]<=290) first--;
    if(last-first<3||end-s->trace_time[first]<115) return false;
    float span=length(sub(s->trace[last],s->trace[first]));
    if(span<3.6f*s->unit) return false;
    float travel=0;
    for(int i=first+1;i<=last;i++) {
        float step=length(sub(s->trace[i],s->trace[i-1]));
        double dt=s->trace_time[i]-s->trace_time[i-1];
        if(dt<=0||step>.14f*s->unit*dt) return false; // a jitter jump, not consistent slow travel
        travel+=step;
    }
    return travel<=1.17f*span;
}

void smart_sample(SmartShape *s,V2 p,double now) {
    if(!s->enabled||!isfinite(p.x)||!isfinite(p.y)) return;
    bool moved=!s->count||length(sub(p,s->anchor))>=s->hold_slop;
    if(!moved&&(!s->touch||s->attempted)) return;
    if(moved) {
        s->anchor=p;s->moved_at=now;s->attempted=false;s->fit.kind=SMART_NONE;
    }
    if(s->count==SMART_TRACE_CAP) {
        for(int j=1;j<s->count/2;j++) {
            s->trace[j]=s->trace[j*2];s->trace_time[j]=s->trace_time[j*2];
        }
        s->count/=2;s->spacing*=1.53f;
    }
    if(!s->count||length(sub(p,s->trace[s->count-1]))>=s->spacing) {
        s->trace[s->count]=p;s->trace_time[s->count++]=now;
        if(!moved&&s->touch&&touch_directed_tail(s)) {
            s->anchor=p;s->moved_at=now;s->attempted=false;
        }
    }
}

bool smart_update(SmartShape *s,double now) {
    if(!s->enabled||s->attempted||s->count<2||now-s->moved_at<SMART_HOLD_MS) return false;
    s->attempted=true;
    if(s->touch) {
        int n=s->count;
        // Don't fit the noisy samples collected after the fingertip settled.
        // Initial movement into the hold neighborhood is retained; later
        // samples can wander within that neighborhood without growing ink geometry.
        while(n>2&&s->trace_time[n-1]-s->moved_at>120) n--;
        s->fit=recognize(s->trace,n,s->unit,true,s->arcs);
        if(!s->fit.kind) {
            // If the local tail rolled backwards before settling, fall back
            // to the last clearly moving point. No earlier path is removed.
            int k=n;
            while(k>2&&s->trace_time[k-1]>s->moved_at) k--;
            if(k<n) s->fit=recognize(s->trace,k,s->unit,true,s->arcs);
        }
    } else {
        V2 end=s->trace[s->count-1];s->trace[s->count-1]=s->anchor;
        s->fit=recognize(s->trace,s->count,s->unit,false,s->arcs);
        s->trace[s->count-1]=end;
    }
    return s->fit.kind!=SMART_NONE;
}

void smart_release(SmartShape *s,V2 p,double now) {
    if(!s->enabled) return;
    if(!s->touch) { smart_sample(s,p,now);smart_update(s,now);return; }
    // A presentation frame may have outrun a delayed release in the queue.
    if(now-s->moved_at<SMART_HOLD_MS) { s->fit.kind=SMART_NONE;return; }
    // A terminal coordinate inside the settling area is release roll, not
    // an intentional MOVE. Apply any completed dwell using capture time.
    if(!s->count||length(sub(p,s->anchor))>15*s->unit) smart_sample(s,p,now);
    smart_update(s,now);
}

static V2 oval(SmartFit fit,float a) { return add(fit.v[0],add(mul(fit.v[1],cosf(a)),mul(fit.v[2],sinf(a)))); }

bool smart_stroke(const SmartShape *s,const Stroke *from,Stroke *into) {
    if(!s->enabled||!s->fit.kind||arrlen(from->pts)<2||from->erase) return false;
    SmartFit f=s->fit;bool close=f.kind!=SMART_LINE&&f.kind!=SMART_ARC;
    V2 path[124];int n=0;
    if(f.kind==SMART_ELLIPSE) {
        for(int i=0;i<SAMPLES;i++) path[n++]=oval(f,2*VX_PI*i/SAMPLES);
    } else if(f.kind==SMART_ARC) {
        int steps=(int)CLAMP(length(f.v[1])*fabsf(f.phase)/(3*s->unit),8,SAMPLES-1);
        for(int i=0;i<=steps;i++) {
            float a=f.phase*i/steps,c=cosf(a),t=sinf(a);
            path[n++]=add(f.v[0],v2(f.v[1].x*c-f.v[1].y*t,f.v[1].x*t+f.v[1].y*c));
        }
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
