// Exercise production stage tool, selection, Break Apart and export preparation
// without faking the document model, timeline evaluator or geometry.
#undef NDEBUG
#include <assert.h>
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#include "../src/app/select.c"

App app;
Ui ui;
static int commits;
void app_commit(void) { hist_commit(app.doc); commits++; }
void app_toast(const char *fmt, ...) { (void)fmt; }
void app_play(bool on) { app.playing=on; }
const char *st_cannot_edit(void) { return NULL; }
V2 st_local(V2 p) { return p; }
V2 st_screen(V2 p) { return p; }
float st_unit(void) { return 1; }
void ui_cursor(int cursor) { (void)cursor; }
Drawing *st_drawing(bool create) {
    Layer *l=doc_active(app.doc);
    return l ? doc_drawing_at(app.doc,l,doc_tl(app.doc)->frame) : NULL;
}
Bitmap *bitmap_get(int id) { (void)id; return NULL; }
static void near(float v,float expected) { assert(fabsf(v-expected)<.001f); }
static void box(Drawing *dr, float x) {
    Item it={.kind=IT_FILL,.color=0xff101010u};
    arrput(it.starts,0);arrput(it.poly,v2(x,0));arrput(it.poly,v2(x+10,0));
    arrput(it.poly,v2(x+10,10));arrput(it.poly,v2(x,10));
    item_bounds(&it);arrput(dr->items,it);
}

static void displayed_art(void) {
    Doc *d=app.doc=doc_new();
    int sym=doc_add_symbol(d,"Eyes",SYM_GRAPHIC);
    Timeline *st=doc_symbol_tl(d,sym); Layer *part=&st->layers[0];
    box(&d->drawings[part->keys[0].d],0);
    part->len=st->len=2;
    doc_insert_key(d,&part,1,2,true);
    box(doc_drawing_for_edit(d,part,2),100);
    Layer *l=doc_active(d);int id=l->id;l->len=12;
    Item it={.kind=IT_INSTANCE,.sym=sym,.first=1,.loop=LOOP_LOOP,.m=mat_id(),.alpha=1};
    arrput(doc_drawing_at(d,l,1)->items,it);
    // Hit testing a different layer with a different key start: active
    // exposure starts at 2, actual eye exposure at 1.
    Layer *blank=doc_add_layer(d,LT_VECTOR,"Working layer");blank->len=12;
    doc_insert_key(d,&blank,1,2,true);d->scene.active=blank->id;d->scene.frame=2;
    assert(hit_any_layer(v2(105,5))==0 && d->scene.active==id);
    assert(hit_item(st_drawing(false),v2(5,5))<0);
    select_item_index_set(0);
    float bounds[4];assert(sel_bounds(st_drawing(false),bounds));near(bounds[0],100);
    select_break_apart();
    Drawing *flattened=st_drawing(false);
    assert(arrlen(flattened->items)==1 && flattened->items[0].kind==IT_FILL);
    near(flattened->items[0].bx0,100);
    select_clear();app.doc=hist_undo(d);doc_free(app.doc);hist_clear();app.doc=NULL;
}

static void posed_export_crop(void) {
    Doc *d=app.doc=doc_new();int graphic=doc_add_symbol(d,"Sleeve",SYM_GRAPHIC);
    Timeline *t=doc_symbol_tl(d,graphic);box(&d->drawings[t->layers[0].keys[0].d],0);
    int nested=doc_add_symbol(d,"Arm",SYM_GRAPHIC);t=doc_symbol_tl(d,nested);
    Layer *inside=&t->layers[0];inside->len=t->len=11;
    Item it={.kind=IT_INSTANCE,.sym=graphic,.first=1,.loop=LOOP_SINGLE,.m=mat_id(),.alpha=1};
    arrput(d->drawings[inside->keys[0].d].items,it);
    doc_insert_key(d,&inside,1,11,false); inside->keys[0].tw=TW_CLASSIC;
    d->drawings[inside->keys[1].d].items[0].m=mat_tr(60,0);
    Layer *l=doc_active(d);l->len=11;it.sym=nested;it.loop=LOOP_LOOP;
    arrput(doc_drawing_at(d,l,1)->items,it);
    doc_insert_key(d,&l,1,11,false); l->keys[0].tw=TW_CLASSIC;
    d->drawings[l->keys[1].d].items[0].m=mat_tr(20,0);
    int b=rig_add_bone(d,0,v2(0,0),v2(20,0)); l->rig_bone=b;
    rig_put_key(d,b,(RigKey){.frame=6,.angle=VX_PI/2});
    // On frame 6 the artwork spans x=40..50 in the rig's local space.
    // The parent bone rotates it to y=40..50. The old crop instead saw 0..10.
    float result[4];ClipSrc clip={.f0=6,.f1=6};
    assert(export_clip_bounds(d,&clip,1,result));
    near(result[0],-10);near(result[1],40);near(result[2],0);near(result[3],50);
    Warp *w=warp_add(d,l->id,rect(5,0,10,10));WarpCorrective c={.driver=b,.angle=VX_PI/2};
    c.offset[0]=v2(4,0);assert(warp_set_corrective(d,w,c));
    assert(export_clip_bounds(d,&clip,1,result));assert(result[3]>=54);
    doc_free(d);app.doc=NULL;
}

static void stage_gestures(void) {
    Doc *d=app.doc=doc_new();app.tool='M'; app.rig_mode=RIG_ADD;
    const V2 starts[]={{0,0},{20,0}}, ends[]={{20,0},{37,5}};
    for (int i=0;i<2;i++) {
        ui.press_pos=ui.in.mouse=starts[i];rig_tool(&(UiResp){.pressed=true,.held=true});
        ui.left_release_event=true;ui.in.mouse=ui.left_release_pos=ends[i];
        rig_tool(&(UiResp){.released=true});ui.left_release_event=false;
    }
    assert(arrlen(d->bones)==2 && d->bones[1].parent==1);
    app.rig_mode=RIG_IK; d->scene.frame=12;int baseline=commits;
    ui.press_pos=ui.in.mouse=ends[1];rig_tool(&(UiResp){.pressed=true,.held=true});
    ui.in.mouse=v2(22,16);rig_tool(&(UiResp){.held=true});
    ui.left_release_event=true;ui.left_release_pos=v2(20,20);rig_tool(&(UiResp){.released=true});
    assert(commits==baseline+1 && rig_has_key(&d->bones[0],12) && rig_has_key(&d->bones[1],12));
    RigMatrix pose[RIG_MAX_BONES+1];rig_evaluate(d,12,pose);
    V2 tip=mat_ap(pose[2].posed,v2(d->bones[1].length,0));near(tip.x,20);near(tip.y,20);
    app.doc=hist_undo(d);assert(!rig_has_key(&app.doc->bones[0],12));
    doc_free(app.doc);hist_clear();app.doc=NULL;
}
int main(void) {
    displayed_art();posed_export_crop();stage_gestures();
    puts("PASS: cross-layer click, current Graphic bounds/Break Apart, posed tween clip crop, real Add/IK drag + undo");
    return 0;
}
