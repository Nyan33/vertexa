#include "model.h"

void mobile_path_setup(MobileDoc *m) { hist_bind(&m->history); }

MobileDoc *mobile_create(void) {
    MobileDoc *m = calloc(1,sizeof(*m));
    if (!m) return NULL;
    m->doc=doc_new();
    m->doc->scene.len=1; // a new phone sketch starts with one frame
    hist_set_limit(20);
    return m;
}
void mobile_destroy(MobileDoc *m) {
    if (!m) return;
    hist_bind(NULL);
    bb_free(&m->brush);
    hist_free(&m->history);
    doc_free(m->doc);
    free(m);
}
void mobile_replace(MobileDoc *m, Doc *d) {
    bb_free(&m->brush);
    m->stroke_layer=0;
    hist_free(&m->history);
    doc_free(m->doc);
    m->doc=d;
}
int mobile_last_frame(MobileDoc *m) {
    int t=MAX(m->doc->scene.len,doc_content_end(m->doc));
    return CLAMP(t,1,RIG_MAX_KEYS);
}
bool mobile_seek(MobileDoc *m,int f) {
    if (f<1 || f>mobile_last_frame(m)) return false;
    mobile_brush_finish(m,false);
    m->doc->scene.frame=f;
    return true;
}
bool mobile_undo(MobileDoc *m,bool redo) {
    mobile_brush_finish(m,false);
    mobile_path_setup(m);
    Doc *d=redo?hist_redo(m->doc):hist_undo(m->doc);
    if (!d) return false;
    m->doc=d;
    d->scene.frame=CLAMP(d->scene.frame,1,mobile_last_frame(m));
    return true;
}

// Stage rendering stays posed. Invert rigid binding for new marks; a
// deformed cage has no single inverse so painting there is intentionally off.
static bool edit_layer(MobileDoc *m,Mat *inv) {
    Doc *d=m->doc;
    Layer *l=doc_active(d);
    if (!l || (l->type!=LT_VECTOR && l->type!=LT_RASTER) || doc_locked(d,l) || doc_hidden(d,l))
        return false;
    if (warp_find(d,l->id)) return false;
    RigMatrix pose[RIG_MAX_BONES+1];
    rig_evaluate(d,d->scene.frame,pose);
    *inv=mat_inv(pose[rig_layer_bone(&d->scene,l,(int)arrlen(d->bones))].delta);
    return true;
}
// IDs are stable because the phone remembers a preset across app restarts.
static const MobileBrushPreset presets[] = {
    {"Ink Pen", "Pressure-sensitive • round", MOBILE_BRUSH_INK,
     {.size=1,.smoothing=7,.pressure=true,.curve={2,{0,1},{.12f,1}},.tip=TIP_ROUND,.aspect=1}, 1},
    {"Sketch Pencil", "Light construction lines", MOBILE_BRUSH_SKETCH,
     {.size=.50f,.smoothing=4,.pressure=true,.curve={3,{0,.55f,1},{.19f,.44f,1}},.tip=TIP_ROUND,.aspect=1}, .62f},
    {"Fineliner", "Fine, even lines • fixed width", MOBILE_BRUSH_INK,
     {.size=.38f,.smoothing=20,.tip=TIP_ROUND,.aspect=1}, 1},
    {"Flex Nib", "Angled oval • tapered ends", MOBILE_BRUSH_INK,
     {.size=1.18f,.smoothing=18,.pressure=true,.curve={2,{0,1},{.15f,1}},.tip=TIP_OVAL,.aspect=.30f,
      .angle=-.70f,.taper_s=.33f,.taper_e=.80f}, 1},
    {"Chisel Marker", "Square nib • translucent", MOBILE_BRUSH_MARKER,
     {.size=.84f,.smoothing=13,.tip=TIP_SQUARE,.aspect=1,.angle=-.48f}, .43f},
    {"Round Marker", "Broad translucent coverage", MOBILE_BRUSH_MARKER,
     {.size=1.26f,.smoothing=28,.pressure=true,.curve={2,{0,1},{.56f,1}},.tip=TIP_ROUND,.aspect=1}, .31f},
};
int mobile_preset_count(void) { return COUNT(presets); }
const MobileBrushPreset *mobile_preset(int id) { return &presets[id>=0&&id<COUNT(presets)?id:0]; }
BrushOpts mobile_preset_options(int id,float size,Color color,bool erase) {
    const MobileBrushPreset *p=mobile_preset(erase?0:id);
    BrushOpts o=p->options;
    o.size *= CLAMP(size,1,160);o.unit=1;
    o.color=col_alpha(color,p->alpha);
    o.erase=erase;
    return o;
}
bool mobile_brush_start(MobileDoc *m,int preset,float size,Color color,bool erase,bool smart,float unit,double now) {
    mobile_brush_finish(m,false);
    if (!edit_layer(m,&m->input_space) || !isfinite(size)) return false;
    m->stroke_layer=m->doc->scene.active;
    m->stroke_frame=m->doc->scene.frame;
    bb_begin(&m->brush,mobile_preset_options(preset,size,color,erase));
    smart_begin(&m->smart,smart&&!erase,unit,now);
    return true;
}
bool mobile_brush_sample(MobileDoc *m,float x,float y,float p,double now) {
    if (!m->stroke_layer || !isfinite(x) || !isfinite(y) || !isfinite(p) ||
        fabsf(x)>1e5f || fabsf(y)>1e5f || arrlen(m->brush.pts)>=8192) return false;
    V2 local=mat_ap(m->input_space,v2(x,y));
    bb_add(&m->brush,local.x,local.y,CLAMP(p,0,1),0);
    smart_sample(&m->smart,local,now);
    return true;
}
int mobile_smart_tick(MobileDoc *m,double now) {
    SmartShape *s=&m->smart;
    if(!m->stroke_layer||!s->enabled||s->attempted||s->count<2) return -1;
    double wait=SMART_HOLD_MS-(now-s->moved_at);
    if(wait>0) return (int)ceil(wait);
    return smart_update(s,now)?0:-1;
}

bool mobile_brush_finish(MobileDoc *m,bool commit) {
    if (!m->stroke_layer) return false;
    Doc *d=m->doc; int f=m->stroke_frame;
    Layer *l=doc_layer(d,m->stroke_layer);
    m->stroke_layer=0;
    if (!commit || !m->brush.started || !l ||
        d->scene.active!=l->id || f!=d->scene.frame || doc_locked(d,l) || doc_hidden(d,l)) {
        bb_free(&m->brush);return false;
    }
    mobile_path_setup(m);
    hist_commit(d);
    Stroke st=bb_finish(&m->brush);
    smart_apply(&m->smart,&st);
    Drawing *dr=doc_drawing_for_edit(d,l,f);
    arrput(dr->items,st);
    d->scene.len=MAX(d->scene.len,f);
    doc_touch(d);
    return true;
}
bool mobile_new_frame(MobileDoc *m,bool copy) {
    mobile_brush_finish(m,false);
    Doc *d=m->doc;
    Layer *l=doc_active(d);
    if (!l || !doc_drawable(l) || doc_locked(d,l) || doc_hidden(d,l)) return false;
    int prev=mobile_last_frame(m);
    if (prev>=RIG_MAX_KEYS) return false;
    int f=prev+1;
    Drawing *source=doc_drawing_at(d,l,d->scene.frame);
    int src=source?(int)(source-d->drawings):-1;
    mobile_path_setup(m);hist_commit(d);
    // Keep other artwork visible if it reaches the previous end.
    for (int i=0;i<arrlen(d->scene.layers);i++) {
        Layer *p=&d->scene.layers[i];
        if (p!=l && doc_drawable(p) && p->len==prev) p->len=f;
    }
    doc_insert_key(d,&l,1,f,true);
    if (copy && src>=0) doc_key_at(l,f)->d=doc_clone_drawing(d,src);
    d->scene.len=d->scene.frame=f;
    return true;
}
static bool mobile_place(MobileDoc *m,Item it,float x,float y) {
    mobile_brush_finish(m,false);
    Mat inv;
    if (!isfinite(x)||!isfinite(y)||!edit_layer(m,&inv)) return false;
    Doc *d=m->doc;Layer *l=doc_active(d);
    V2 p=mat_ap(inv,v2(x,y));
    it.m=mat_mul(mat_tr(p.x,p.y),it.m);
    mobile_path_setup(m);hist_commit(d);
    Drawing *dr=doc_drawing_for_edit(d,l,d->scene.frame);
    arrput(dr->items,it);doc_touch(d);
    return true;
}
bool mobile_place_symbol(MobileDoc *m,int sym,float x,float y) {
    if (!doc_symbol(m->doc,sym)) return false;
    return mobile_place(m,(Item){.kind=IT_INSTANCE,.sym=sym,.first=1,.loop=LOOP_SINGLE,.m=mat_id(),.alpha=1},x,y);
}
bool mobile_place_bitmap(MobileDoc *m,int id,float x,float y) {
    Bitmap *bm=bitmap_get(id);
    if (!bm) return false;
    float s=MIN(1.f,.4f * m->doc->w / MAX(1,bm->w));
    Mat to=mat_mul(mat_tr(-bm->w*s*.5f,-bm->h*s*.5f),mat_scale(s,s));
    bool ok=mobile_place(m,(Item){.kind=IT_BITMAP,.sym=id,.m=to,.alpha=1},x,y);
    if (ok) doc_add_bitmap(m->doc,id);
    return ok;
}
bool mobile_pick_frame(MobileDoc *m,int item,int variant) {
    Doc *d=m->doc; Layer *l=doc_active(d);int f=d->scene.frame;
    if (!doc_can_pick_symbol_frame(d,l,f,item,true)) return false;
    Key *k=doc_key_for(l,f);Item *it=&d->drawings[k->d].items[item];
    if (variant<1||variant>doc_symbol_len(d,it->sym)||(k->f==f && it->first==variant && it->loop==LOOP_SINGLE))
        return false;
    mobile_brush_finish(m,false);
    mobile_path_setup(m);hist_commit(d);
    return doc_pick_symbol_frame(d,l,f,item,variant,true);
}
