#include "model.h"

enum { GROUP=1, END=2, STROKE=3, FILL=4, BITMAP=5, NIB=6 };
enum { PACKET_LIMIT=1500000 };
typedef struct { int32_t **v; Doc *d; } Writer;
typedef struct { Mat parent, pose; const Warp *warp; const WarpKey *key; } Space;
static int32_t asint(float x) { int32_t n;memcpy(&n,&x,sizeof(n));return n; }
static void put(Writer w,int32_t x) { arrput(*w.v,x); }
static void putf(Writer w,float x) { put(w,asint(x)); }
static bool room(Writer w) { return arrlen(*w.v)<PACKET_LIMIT; }
static u32 argb(Color c) { return (c & 0xff000000u) | col_rgb(c); }
static V2 point(Space s,V2 p) {
    p=mat_ap(s.parent,p);
    if (s.warp) p=warp_point(s.warp,s.key,p);
    return mat_ap(s.pose,p);
}
static void group(Writer w,float alpha) { put(w,GROUP);put(w,(int)lroundf(255*CLAMP(alpha,0,1))); }

static void stroke(Writer w,const Stroke *it,Space s) {
    if (!room(w) || !arrlen(it->pts)) return;
    if (fabsf(it->bx0)>1e5f || fabsf(it->by0)>1e5f || fabsf(it->bx1)>1e5f ||
        fabsf(it->by1)>1e5f || arrlen(it->pts)>8192) return;
    const SPt *p=brush_resample(it,5);
    int n=(int)MIN(arrlen(p),PACKET_LIMIT/3);
    if (n<1) return;
    // Express the path in unit-circle / unit-square nib space. Canvas
    // sweeps that shape and applies this same affine to the outline, so an
    // existing rotated or scaled Graphic keeps its correct nib proportions.
    Mat world=mat_mul(s.pose,s.parent);
    bool nib=it->tip==TIP_OVAL || it->tip==TIP_SQUARE;
    Mat shape={world.a,world.b,world.c,world.d,0,0};
    shape=mat_mul(shape,mat_rot(it->angle));
    if (it->tip==TIP_OVAL) shape=mat_mul(shape,mat_scale(1,CLAMP(it->aspect,.05f,4)));
    nib=nib && fabsf(mat_det(shape))>.00001f;
    put(w,nib?NIB:STROKE);put(w,argb(it->color));put(w,it->erase);put(w,n);
    Mat inv=mat_id();
    float radius=mat_scalef(s.parent)*mat_scalef(s.pose);
    if (nib) {
        put(w,it->tip==TIP_SQUARE);
        putf(w,shape.a);putf(w,shape.b);putf(w,shape.c);putf(w,shape.d);
        inv=mat_inv(shape);radius=1;
    }
    for (int i=0;i<n;i++) {
        V2 at=mat_ap(inv,point(s,v2(p[i].x,p[i].y)));
        putf(w,at.x);putf(w,at.y);putf(w,MAX(.05f,p[i].r*radius));
    }
}
static void fill(Writer w,const Item *it,Space s) {
    if (!room(w)||arrlen(it->poly)<3||!arrlen(it->starts)) return;
    Color c=it->grad && arrlen(it->stops)?gradient_sample(it->stops,(int)arrlen(it->stops),.5f):it->color;
    put(w,FILL);put(w,argb(c));put(w,it->erase);
    int n=0, at=(int)arrlen(*w.v);put(w,0);
    for (int j=0;j<arrlen(it->starts) && room(w);j++) {
        int f=it->starts[j], e=j+1<arrlen(it->starts)?it->starts[j+1]:(int)arrlen(it->poly);
        if (f<0 || e>arrlen(it->poly) || e-f<3) continue;
        for (int i=f;i<e && room(w);i++) {
            V2 a=it->poly[i], z=it->poly[i+1<e?i+1:f];
            // Approximate the curved cage by sub-dividing affected straight edges.
            int steps=s.warp?(int)CLAMP(ceilf(hypotf(z.x-a.x,z.y-a.y)/8),1.f,64.f):1;
            for (int k=0;k<steps;k++) {
                float t=k/(float)steps;V2 p=point(s,v2(lerpf(a.x,z.x,t),lerpf(a.y,z.y,t)));
                putf(w,p.x);putf(w,p.y);put(w,i==f&&k==0);n++;
            }
        }
    }
    (*w.v)[at]=n;
}
static void timeline(Writer w,Timeline *t,int f,Space s,int depth,const RigMatrix *rig);
static void item(Writer w,const Item *it,int off,Space s,int depth) {
    if (!room(w)||depth>=12) return;
    if (it->kind==IT_STROKE) stroke(w,it,s);
    else if (it->kind==IT_FILL || it->kind==IT_TEXT) fill(w,it,s);
    else if (it->kind==IT_BITMAP) {
        Mat m=mat_mul(s.pose,mat_mul(s.parent,it->m));
        put(w,BITMAP);put(w,it->sym);put(w,(int)lroundf(255*CLAMP(it->alpha,0,1)));
        putf(w,m.a);putf(w,m.b);putf(w,m.c);putf(w,m.d);putf(w,m.tx);putf(w,m.ty);
    } else if (it->kind==IT_INSTANCE) {
        Timeline *t=doc_symbol_tl(w.d,it->sym);
        if (!t) return;
        s.parent=mat_mul(s.parent,it->m);
        bool iso=it->alpha<.999f;
        if (iso) group(w,it->alpha);
        timeline(w,t,symbol_frame(w.d,it,off),s,depth+1,NULL);
        if (iso) put(w,END);
    }
}
static bool visible(Timeline *t,Layer *l) {
    for (int depth=0;l && depth<64;depth++) {
        if (l->hidden && l->type!=LT_MASK) return false;
        int parent=l->parent;
        l=NULL;
        if (parent) for (int i=0;i<arrlen(t->layers);i++) if (t->layers[i].id==parent) { l=&t->layers[i];break; }
    }
    return true;
}
static void timeline(Writer w,Timeline *t,int f,Space s,int depth,const RigMatrix *rig) {
    for (int i=(int)arrlen(t->layers)-1;i>=0 && room(w);i--) {
        Layer *l=&t->layers[i];
        if ((l->type!=LT_VECTOR && l->type!=LT_RASTER) || !visible(t,l)) continue;
        Key *k=doc_key_for(l,f);
        if (!k || k->d<0 || k->d>=arrlen(w.d->drawings)) continue;
        Drawing *dr=&w.d->drawings[k->d];int off=f-k->f;
        Space at=s;WarpKey shape;
        if (rig) {
            at.pose=rig[rig_layer_bone(t,l,(int)arrlen(w.d->bones))].delta;
            const Warp *warp=warp_find(w.d,l->id);
            if (warp) {
                shape=warp_evaluate(w.d,warp,f,rig);
                if (warp_max_offset(&shape)>.001f) { at.warp=warp;at.key=&shape; }
            }
        }
        bool iso=l->opacity<.999f;
        for (int j=0;j<arrlen(dr->items) && !iso;j++) iso=dr->items[j].erase;
        if (iso) group(w,l->opacity);
        int next=(int)(k-l->keys)+1;
        if (off && k->tw==TW_CLASSIC && arrlen(dr->items)==1 && item_placed(&dr->items[0]) &&
            next<arrlen(l->keys) && l->keys[next].d>=0 && l->keys[next].d<arrlen(w.d->drawings)) {
            Drawing *b=&w.d->drawings[l->keys[next].d];
            if (arrlen(b->items)==1 && b->items[0].kind==dr->items[0].kind) {
                Item a=dr->items[0];float u=key_ease(k,off/(float)(l->keys[next].f-k->f));
                a.m=doc_tween_matrix(a.m,b->items[0].m,u);a.alpha=lerpf(a.alpha,b->items[0].alpha,u);
                item(w,&a,off,at,depth);
                if (iso) put(w,END);
                continue;
            }
        }
        for (int j=0;j<arrlen(dr->items)&&room(w);j++) item(w,&dr->items[j],off,at,depth);
        if (iso) put(w,END);
    }
}
void mobile_scene(MobileDoc *m,int f,int32_t **p) {
    Doc *d=m->doc;RigMatrix rig[RIG_MAX_BONES+1];
    rig_evaluate(d,f,rig);
    timeline((Writer){p,d},&d->scene,f,(Space){.parent=mat_id(),.pose=mat_id()},0,rig);
}
void mobile_live(MobileDoc *m,int32_t **p) {
    if (!m->stroke_layer || !m->brush.started) return;
    Stroke live;bb_live(&m->brush,&live);
    // An eraser preview is displayed as a cursor, not destructive paint.
    if (!live.erase) {
        Stroke snapped;bool fit=smart_stroke(&m->smart,&live,&snapped);
        stroke((Writer){p,m->doc},fit?&snapped:&live,(Space){.parent=mat_id(),.pose=mat_inv(m->input_space)});
        if(fit) arrfree(snapped.pts);
    }
}


// This is a real ink stroke (same Builder and packet as on stage), just
// sampled along a fixed curve with a low-high-low pressure gesture.
void mobile_brush_preview(int preset,int32_t **p) {
    Builder b;
    bb_begin(&b,mobile_preset_options(preset,19,hex(0x342b44),false));
    for (int i=0;i<=80;i++) {
        float t=i/80.f;
        bb_add(&b,17+206*t,28 + 9*sinf(2*VX_PI*(t+.12f)),.19f+.80f*sinf(VX_PI*t),0);
    }
    Stroke it=bb_finish(&b);
    stroke((Writer){p,NULL},&it,(Space){.parent=mat_id(),.pose=mat_id()});
    item_free(&it);
}
