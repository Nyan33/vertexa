#undef NDEBUG
#include <assert.h>

#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"
#include "doc/doc.h"
#include "platform/platform.h"

FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }
void plat_remove(const char *path) { remove(path); }
bool plat_replace_file(const char *from, const char *to) { remove(to); return rename(from, to) == 0; }
Sound *sound_get(int id) { (void)id; return NULL; }
int sound_add(const char *name, const u8 *data, u32 size, char *err, int cap) {
    (void)name; (void)data; (void)size; (void)err; (void)cap; return 0;
}

static void near(float v, float expected) { assert(fabsf(v - expected) < .001f); }

static void fk(void) {
    Doc *d = doc_new();
    int root = rig_add_bone(d, 0, v2(0,0), v2(10,0));
    int child = rig_add_bone(d, root, v2(10,0), v2(20,0));
    assert(root == 1 && child == 2);
    RigMatrix pose[RIG_MAX_BONES+1];
    rig_put_key(d, root, (RigKey){.frame=11,.angle=VX_PI/2});
    rig_evaluate(d, 6, pose);
    V2 mid = mat_ap(pose[child].delta, v2(20,0));
    near(mid.x, sqrtf(200)); near(mid.y, sqrtf(200));
    rig_evaluate(d, 11, pose);
    V2 end = mat_ap(pose[child].delta, v2(20,0));
    near(end.x, 0); near(end.y, 20);
    doc_active(d)->rig_bone = child;
    hist_commit(d);
    assert(!rig_delete_bone(d, root));
    assert(rig_delete_bone(d, child));
    assert(!doc_active(d)->rig_bone);
    d = hist_undo(d);
    assert(arrlen(d->bones) == 2 && doc_active(d)->rig_bone == child);
    doc_free(d); hist_clear();
}

static void ik_and_setup(void) {
    Doc *d = doc_new();
    int root = rig_add_bone(d, 0, v2(4,2), v2(14,2));
    int elbow = rig_add_bone(d, root, v2(14,2), v2(22,2));
    int control = rig_add_bone(d, 0, v2(0,0), v2(0,8));
    doc_active(d)->rig_bone = elbow;
    assert(!rig_can_reparent(d, root, elbow));  // no cycles
    assert(rig_adjust_rest(d, root, v2(14,2), true));
    near(d->bones[elbow-1].origin.x, 10);
    near(d->bones[elbow-1].origin.y, 0);
    assert(rig_adjust_rest(d, root, v2(4,12), true));
    RigMatrix pose[RIG_MAX_BONES+1];
    rig_evaluate(d, 0, pose);
    V2 p = mat_ap(pose[elbow].rest, v2(8,0));
    near(p.x, 12); near(p.y, 12);
    hist_commit(d);
    root = rig_reparent(d, root, control);
    elbow = doc_active(d)->rig_bone;
    assert(root > 1 && elbow > root);
    rig_evaluate(d, 0, pose);
    V2 q = mat_ap(pose[elbow].rest, v2(8,0));
    near(q.x, p.x); near(q.y, p.y);
    RigIK ik;
    RigKey a, b;
    V2 target = v2(15,4);
    assert(rig_ik_init(d, elbow, 8, &ik));
    for (int flip = 0; flip < 2; flip++) {
        assert(rig_ik_solve(&ik, target, flip, &a, &b));
        assert(rig_put_key(d, ik.upper, a) && rig_put_key(d, ik.lower, b));
        rig_evaluate(d, 8, pose);
        q = mat_ap(pose[elbow].posed, v2(8,0));
        near(q.x, target.x); near(q.y, target.y);
    }
    assert(rig_ik_solve(&ik, v2(104,2), false, &a, &b));
    assert(rig_put_key(d, ik.upper, a) && rig_put_key(d, ik.lower, b));
    rig_evaluate(d, 8, pose);
    q = mat_ap(pose[elbow].posed, v2(8,0));
    near(q.x, 22); near(q.y, 2);  // unreachable target clamps to reach
    assert(!rig_can_reparent(d, root, 0));
    d = hist_undo(d);
    assert(doc_active(d)->rig_bone == 2);
    doc_free(d); hist_clear();
}

static Layer *named_layer(Doc *d, const char *name) {
    for (int i = 0; i < arrlen(d->scene.layers); i++) if (!strcmp(d->scene.layers[i].name, name)) return &d->scene.layers[i];
    return NULL;
}
static void verify_demo_symbols(Doc *d) {
    const char *layers[] = {"Eyes - Graphic symbol", "Mouth - Graphic symbol", "Hand - Graphic symbol"};
    const char *labels[] = {"Blink", "Ah", "Fist"};
    int f[] = {19, 15, 33}, z[] = {22, 24, 42};
    for (int i = 0; i < 3; i++) {
        Layer *l = named_layer(d, layers[i]);
        assert(l && l->rig_bone > 0);
        Drawing *prior = doc_drawing_at(d, l, f[i]-1);
        Drawing *during = doc_drawing_at(d, l, f[i]);
        Drawing *after = doc_drawing_at(d, l, z[i]);
        assert(prior && during && after && prior != during && during != after);
        const Item *a = &prior->items[0], *b = &during->items[0], *c = &after->items[0];
        assert(a->kind == IT_INSTANCE && a->sym == b->sym && a->sym == c->sym);
        assert(a->loop == LOOP_SINGLE && b->loop == LOOP_SINGLE && c->loop == LOOP_SINGLE);
        assert(a->first == 1 && b->first == 2 && c->first == 1);
        assert(!strcmp(doc_symbol_frame_label(d, a->sym, 2), labels[i]));
    }
}
static void switches(void) {
    Doc *d = rig_demo_doc();
    verify_demo_symbols(d);
    Layer *l = named_layer(d, "Eyes - Graphic symbol");
    l->keys[0].tw = TW_CLASSIC;
    assert(!doc_pick_symbol_frame(d, l, 10, 0, 2, true));
    assert(doc_pick_symbol_frame(d, l, 10, 0, 2, false));
    assert(!doc_key_at(l, 10) && doc_drawing_at(d, l, 9)->items[0].first == 2);
    l->keys[0].tw = TW_NONE;
    hist_commit(d);
    assert(doc_pick_symbol_frame(d, l, 12, 0, 1, true));
    assert(doc_drawing_at(d, l, 11)->items[0].first == 2);
    assert(doc_drawing_at(d, l, 12)->items[0].first == 1);
    assert(!doc_pick_symbol_frame(d, l, 13, 0, 99, true));
    l->locked = true;
    assert(!doc_pick_symbol_frame(d, l, 14, 0, 2, true));
    d = hist_undo(d);
    l = named_layer(d, "Eyes - Graphic symbol");
    assert(!doc_key_at(l, 12) && doc_drawing_at(d, l, 12)->items[0].first == 2);
    doc_free(d); hist_clear();
}

static void warp_regression(void) {
    Doc *d=doc_new();
    Layer *l=doc_add_layer(d,LT_VECTOR,"Warp test");
    const int id=l->id;
    assert(!warp_add(d,id,rect(0,0,0,10)));
    Warp *w=warp_add(d,id,rect(10,20,100,80));
    assert(w && !warp_add(d,id,w->box));
    WarpKey k={.frame=11};
    for (int i=0;i<WARP_POINTS;i++) k.offset[i]=v2(i*.75f,-i*.25f);
    assert(warp_put_key(d,w,k) && warp_has_key(w,11));
    WarpKey mid=warp_at(w,6);
    for (int i=0;i<WARP_POINTS;i++) {
        V2 p=warp_node(w,i), q=warp_point(w,&k,p), h=warp_point(w,&mid,p);
        near(q.x,p.x+k.offset[i].x); near(q.y,p.y+k.offset[i].y);
        near(h.x,p.x+k.offset[i].x*.5f); near(h.y,p.y+k.offset[i].y*.5f);
    }
    V2 p=warp_point(w,&k,v2(200,45));
    near(p.x,200); near(p.y,45);  // outside feather returns original art
    WarpKey invalid=k;
    invalid.offset[4].x=NAN;
    assert(!warp_put_key(d,w,invalid));
    hist_commit(d);
    assert(warp_delete_key(d,w,11) && !warp_has_key(w,11));
    d=hist_undo(d);
    assert(warp_has_key(warp_find(d,id),11));  // deep copy, not shared keys
    assert(doc_save(d,"warp-only-test.vxa"));
    char err[100];
    Doc *open=doc_load("warp-only-test.vxa",err,sizeof(err));
    assert(open && !arrlen(open->bones));
    w=warp_find(open,id);
    assert(w && warp_has_key(w,11));
    WarpKey a=warp_at(w,6);
    near(a.offset[8].x,mid.offset[8].x);
    doc_delete_layer(open,id);
    assert(!warp_find(open,id)); // cannot orphan a deformer after deletion
    doc_free(open); doc_free(d); hist_clear(); remove("warp-only-test.vxa");
}

static void verify_demo_controls(Doc *d) {
    Layer *l=named_layer(d,"Sleeve - upper arm");
    assert(l);
    Warp *w=warp_find(d,l->id);
    assert(w && w->corrective.driver==5 && arrlen(w->keys)==0);
    RigBone *forearm=&d->bones[4];
    RigTargetKey pin=rig_target_at(forearm,24);
    assert(pin.enabled && !rig_target_at(forearm,23).enabled && !rig_target_at(forearm,43).enabled);
    RigMatrix pose[RIG_MAX_BONES+1];
    float min=1e6f, max=-1e6f;
    for (int f=24;f<=43;f++) {
        rig_evaluate(d,f,pose);
        V2 tip=mat_ap(pose[5].posed,v2(forearm->length,0));
        near(pin.position.x,tip.x);
        near(pin.position.y,tip.y);
        float offset=warp_evaluate(d,w,f,pose).offset[8].x;
        min=MIN(min,offset); max=MAX(max,offset);
    }
    assert(max-min > 1);  // the sleeve follows the evaluated bend while the tip stays still
}

static void target_regression(void) {
    Doc *d = doc_new();
    int torso = rig_add_bone(d, 0, v2(0,0), v2(0,8));
    int upper = rig_add_bone(d, torso, v2(0,0), v2(10,0));
    int lower = rig_add_bone(d, upper, v2(10,0), v2(20,0));
    int hand = rig_add_bone(d, lower, v2(20,0), v2(25,0));
    int sister = rig_add_bone(d, upper, v2(10,0), v2(16,3));
    assert(sister == 5 && !rig_target_can_bind(d, torso));
    assert(rig_put_key(d, torso, (RigKey){.frame=1,.angle=-.2f}));
    assert(rig_put_key(d, torso, (RigKey){.frame=15,.angle=.3f,.offset={4,2}}));
    assert(rig_target_put(d, lower, (RigTargetKey){.frame=4,.position={12,6},.enabled=true}));
    assert(rig_target_put(d, lower, (RigTargetKey){.frame=10,.position={12,6},.enabled=true}));
    assert(rig_target_put(d, lower, (RigTargetKey){.frame=14,.position={15,2},.enabled=true,.flip=true}));
    assert(rig_target_put(d, lower, (RigTargetKey){.frame=17,.position={0,0},.enabled=false}));
    assert(!rig_target_can_bind(d, upper) && !rig_target_can_bind(d, sister) && !rig_target_can_bind(d, hand));
    assert(!rig_target_put(d, sister, (RigTargetKey){.frame=4,.position={8,4},.enabled=true}));
    assert(!rig_target_at(&d->bones[lower - 1], 3).enabled);
    RigMatrix pose[RIG_MAX_BONES + 1];
    for (int f = 4; f < 17; f++) {
        RigTargetKey k = rig_target_at(&d->bones[lower - 1], f);
        assert(k.enabled && k.flip == (f >= 14));
        V2 expected = f <= 10 ? v2(12,6) : f >= 14 ? v2(15,2) :
            v2(lerpf(12,15,(f-10)/4.f), lerpf(6,2,(f-10)/4.f));
        near(k.position.x,expected.x); near(k.position.y,expected.y);
        rig_evaluate(d,f,pose);
        V2 tip = mat_ap(pose[lower].posed,v2(10,0));
        V2 hand_root = mat_ap(pose[hand].posed,v2(0,0));
        near(tip.x,expected.x); near(tip.y,expected.y);
        near(hand_root.x,tip.x); near(hand_root.y,tip.y);
        V2 elbow = mat_ap(pose[lower].posed,v2(0,0)), shoulder = mat_ap(pose[upper].posed,v2(0,0));
        float bend = (elbow.x-shoulder.x)*(tip.y-elbow.y)-(elbow.y-shoulder.y)*(tip.x-elbow.x);
        assert(k.flip ? bend < 0 : bend > 0);
    }
    rig_evaluate(d,17,pose);
    near(mat_ap(pose[lower].posed,v2(10,0)).x,4.f+20.f*cosf(.3f));
    rig_evaluate(d,0,pose);
    near(mat_ap(pose[lower].posed,v2(10,0)).x,20);
    assert(rig_target_put(d, lower, (RigTargetKey){.frame=20,.position={1000,1000},.enabled=true}));
    rig_evaluate(d,20,pose);
    V2 tip = mat_ap(pose[lower].posed,v2(10,0));
    near(hypotf(tip.x-4.f,tip.y-2.f),20.f);
    hist_commit(d);
    assert(rig_target_remove(d, lower, 14));
    assert(!rig_target_has_key(&d->bones[lower - 1],14));
    d = hist_undo(d);
    assert(rig_target_has_key(&d->bones[lower - 1],14));
    doc_free(d); hist_clear();
}

static void bone_corrective(void) {
    Doc *d = doc_new();
    int upper = rig_add_bone(d, 0, v2(0,0), v2(10,0));
    int lower = rig_add_bone(d, upper, v2(10,0), v2(15,5));  // nonzero rest angle
    int ctrl = rig_add_bone(d, 0, v2(0,0), v2(0,10));
    Warp *w = warp_add(d, doc_active(d)->id, rect(0,0,20,20));
    WarpCorrective c = {.driver=lower,.angle=-1};
    c.offset[4] = v2(9,-3);
    WarpCorrective bad = c;
    bad.angle = NAN;
    assert(!warp_set_corrective(d,w,bad));
    bad = c; bad.driver = RIG_MAX_BONES;
    assert(!warp_set_corrective(d,w,bad));
    assert(warp_set_corrective(d,w,c));
    assert(rig_reparent(d,upper,ctrl) == 2);
    upper = 2; lower = 3;
    assert(w->corrective.driver == lower);
    assert(rig_put_key(d,upper,(RigKey){.frame=6,.angle=1.2f}));
    assert(rig_put_key(d,lower,(RigKey){.frame=11,.angle=-1}));
    assert(rig_put_key(d,lower,(RigKey){.frame=16,.angle=.5f}));
    assert(rig_put_key(d,lower,(RigKey){.frame=21,.angle=-1.5f}));
    WarpKey shape = {.frame=1}; shape.offset[4] = v2(2,7);
    assert(warp_put_key(d,w,shape));
    RigMatrix pose[RIG_MAX_BONES+1];
    rig_evaluate(d,6,pose);
    near(rig_pose_angle(d,lower,pose),-.5f);
    near(warp_corrective_weight(d,w,pose),.5f);
    WarpKey evaluated = warp_evaluate(d,w,6,pose);
    near(evaluated.offset[4].x,6.5f); near(evaluated.offset[4].y,5.5f);
    near(warp_at(w,6).offset[4].x,2); // evaluation never writes to the timeline
    rig_evaluate(d,16,pose);
    near(warp_corrective_weight(d,w,pose),0);
    rig_evaluate(d,21,pose);
    near(warp_corrective_weight(d,w,pose),1);
    // Downstream users must consume the actual evaluated matrix, not raw FK.
    pose[lower].posed = mat_mul(pose[upper].posed, mat_rot(d->bones[lower-1].angle - .25f));
    near(warp_corrective_weight(d,w,pose),.25f);
    hist_commit(d);
    assert(rig_delete_bone(d,lower) && !w->corrective.driver);
    d = hist_undo(d);
    assert(d->warps[0].corrective.driver == lower);
    assert(rig_delete_bone(d,lower) && !d->warps[0].corrective.driver);
    doc_free(d); hist_clear();
}


// A face switch on one exposure may also share that drawing with a looping
// prop, a play-once mouth and a held hand. Only the picked item may change.
static void picker_preserves_other_clocks(void) {
    Doc *d=doc_new();
    int sym=doc_add_symbol(d,"Variants",SYM_GRAPHIC);
    doc_symbol_tl(d,sym)->layers[0].len=8;
    Layer *l=doc_active(d); l->len=22;
    Drawing *dr=doc_drawing_at(d,l,1);
    Item it={.kind=IT_INSTANCE,.sym=sym,.first=2,.loop=LOOP_SINGLE};
    arrput(dr->items,it);
    it.loop=LOOP_LOOP; arrput(dr->items,it);
    it.loop=LOOP_ONCE; arrput(dr->items,it);
    it.loop=LOOP_SINGLE; arrput(dr->items,it);
    const int cuts[]={4,12,17}; // before and after the once-only clock ends
    hist_commit(d);
    for (int j=0;j<3;j++) assert(doc_pick_symbol_frame(d,l,cuts[j],0,j+3,true));
    for (int f=1;f<=22;f++) {
        Key *k=doc_key_for(l,f); Item *items=d->drawings[k->d].items;
        int off=f-k->f;
        assert(symbol_frame(d,&items[0],off)==(f<4?2:f<12?3:f<17?4:5));
        assert(symbol_frame(d,&items[1],off)==f%8+1);
        assert(symbol_frame(d,&items[2],off)==MIN(f+1,8));
        assert(symbol_frame(d,&items[3],off)==2);
    }
    d=hist_undo(d); assert(arrlen(doc_active(d)->keys)==1);
    doc_free(d);hist_clear();
}

static void move_exposure_independently(void) {
    Doc *d=doc_new();
    int sym=doc_add_symbol(d,"Animated eyes",SYM_GRAPHIC);
    doc_symbol_tl(d,sym)->layers[0].len=8;
    Layer *l=doc_active(d); l->len=16;
    arrput(doc_drawing_at(d,l,1)->items, ((Item){.kind=IT_INSTANCE,.sym=sym,.first=2,.loop=LOOP_LOOP}));
    strcpy(l->keys[0].label,"Face");
    hist_commit(d);
    doc_move_frames(d,&l,1,4,5,4);
    Key *a=doc_key_at(l,1), *b=doc_key_at(l,8);
    assert(a && b && a->d!=b->d && !strcmp(a->label,"Face") && !*b->label);
    assert(symbol_frame(d,&d->drawings[b->d].items[0],0)==5);
    assert(doc_pick_symbol_frame(d,l,8,0,7,true));
    assert(d->drawings[a->d].items[0].loop==LOOP_LOOP);
    doc_insert_key(d,&l,1,8,true);
    int recycled=doc_new_drawing(d);
    assert(recycled!=a->d && d->drawings[a->d].items[0].first==2);
    d=hist_undo(d); assert(arrlen(doc_active(d)->keys)==1);
    // Whole camera keys (not just frame numbers) move along with the character.
    l=doc_add_layer(d,LT_CAMERA,"Camera"); l->len=12;
    doc_insert_key(d,&l,1,4,false);
    a=doc_key_at(l,4); a->cam[0]=45; a->cam[2]=1.5f; a->ease=EASE_CUSTOM; key_ease_custom_default(a);
    Key original=*a; doc_move_frames(d,&l,1,4,4,3);
    b=doc_key_at(l,7);assert(b && b->cam[0]==45 && b->cam[2]==1.5f && b->ease==original.ease && b->nez==original.nez);
    assert(!memcmp(b->ez,original.ez,sizeof(b->ez)));
    doc_free(d);hist_clear();
}

static void near_pose(Mat m, Mat n) {
    near(m.a,n.a); near(m.b,n.b); near(m.c,n.c); near(m.d,n.d); near(m.tx,n.tx); near(m.ty,n.ty);
}
static void release_and_singularities(void) {
    for (int match=0; match<=1; match++) for (int when=11;when<=14;when+=3) {
        Doc *d=doc_new();
        int root=rig_add_bone(d,0,v2(1,2),v2(11,2));
        int a=rig_add_bone(d,root,v2(1,2),v2(11,2));
        int b=rig_add_bone(d,a,v2(11,2),v2(18,3));
        int hand=rig_add_bone(d,b,v2(18,3),v2(22,3));
        rig_put_key(d,root,(RigKey){.frame=18,.angle=.6f,.offset={1,2}});
        rig_put_key(d,b,(RigKey){.frame=18,.angle=-.8f,.offset={1,0}});
        rig_target_put(d,b,(RigTargetKey){.frame=4,.position={12,2},.enabled=true,.flip=true});
        rig_target_put(d,b,(RigTargetKey){.frame=14,.position={12,8},.enabled=true,.flip=true});
        Warp *w=warp_add(d,doc_active(d)->id,rect(1,2,10,10));
        assert(warp_set_corrective(d,w,(WarpCorrective){.driver=b,.angle=-1,.offset={{3,0}}}));
        RigMatrix poses[15][RIG_MAX_BONES+1];
        for (int f=1;f<=when;f++) rig_evaluate(d,f,poses[f]);
        hist_commit(d);
        assert(rig_target_release(d,b,when,match));
        assert(!rig_target_release(d,b,when,match));
        assert(!rig_target_at(&d->bones[b-1],when).enabled);
        char err[128];
        assert(doc_save(d,"rig-release.vxa"));
        Doc *again=doc_load("rig-release.vxa",err,sizeof(err));assert(again);remove("rig-release.vxa");
        RigMatrix now[RIG_MAX_BONES+1];
        for (int f=1;f<=when;f++) {
            rig_evaluate(again,f,now);
            if (f<when || match) {
                for (int j=1;j<=hand;j++) near_pose(now[j].posed,poses[f][j].posed);
                near(warp_evaluate(again,&again->warps[0],f,now).offset[0].x,
                     warp_evaluate(d,w,f,poses[f]).offset[0].x);
            } else assert(hypotf(now[hand].posed.tx-poses[f][hand].posed.tx,
                                 now[hand].posed.ty-poses[f][hand].posed.ty)>1);
        }
        doc_free(again);
        d=hist_undo(d); assert(rig_target_at(&d->bones[b-1],when).enabled);
        assert(arrlen(d->bones[b-1].targets)==2 && arrlen(d->bones[a-1].keys)==0);
        doc_free(d); hist_clear();
    }
    // A pin at the shoulder of an already folded arm must not turn its elbow.
    Doc *d=doc_new();
    int a=rig_add_bone(d,0,v2(4,3),v2(10,11));
    int b=rig_add_bone(d,a,v2(10,11),v2(4,3));
    RigMatrix prior[RIG_MAX_BONES+1],now[RIG_MAX_BONES+1];
    rig_evaluate(d,1,prior);
    V2 tip=mat_ap(prior[b].posed,v2(d->bones[b-1].length,0));
    rig_target_put(d,b,(RigTargetKey){.frame=1,.position=tip,.enabled=true});
    rig_evaluate(d,1,now);
    near_pose(prior[b].posed,now[b].posed);near_pose(prior[a].posed,now[a].posed);
    doc_free(d);
}

int main(int argc, char **argv) {
    fk();
    ik_and_setup();
    switches();
    picker_preserves_other_clocks();
    move_exposure_independently();
    release_and_singularities();
    warp_regression();
    target_regression();
    bone_corrective();
    Doc *d = rig_demo_doc();
    assert(arrlen(d->bones) == 5 && arrlen(d->scene.layers) > 6);
    RigMatrix pose[RIG_MAX_BONES+1], copy[RIG_MAX_BONES+1];
    rig_evaluate(d, 18, pose);
    verify_demo_controls(d);
    const char *path = argc > 1 ? argv[1] : "mika-rig-test.vxa";
    assert(doc_save(d, path));
    char err[160];
    Doc *loaded = doc_load(path, err, sizeof(err));
    assert(loaded && arrlen(loaded->bones) == 5 && loaded->scene.len == 48);
    verify_demo_symbols(loaded);
    verify_demo_controls(loaded);
    Warp *warp=warp_find(loaded,doc_active(loaded)->id);
    assert(warp && warp_has_key(warp,18));
    near(warp_at(warp,18).offset[8].x,23);
    rig_evaluate(loaded, 18, copy);
    for (int i = 0; i <= 5; i++) assert(mat_eq(copy[i].delta, pose[i].delta));
    for (int i = 0; i < arrlen(d->scene.layers); i++) assert(d->scene.layers[i].rig_bone == loaded->scene.layers[i].rig_bone);
    assert(rig_layer_bone(&loaded->scene, doc_active(loaded), 5) > 0);
    while (arrlen(loaded->warps)) assert(warp_delete(loaded,loaded->warps[0].layer));
    assert(rig_target_remove(loaded,5,43));
    assert(rig_target_remove(loaded,5,24));
    assert(doc_save(loaded,"bone-only-test.vxa"));
    FILE *old = fopen("bone-only-test.vxa","rb");
    u32 old_hdr[2];
    assert(old && fread(old_hdr,sizeof(*old_hdr),2,old)==2 && old_hdr[1]==7);
    fclose(old);
    Doc *legacy = doc_load("bone-only-test.vxa",err,sizeof(err));
    assert(legacy && arrlen(legacy->bones)==5 && !arrlen(legacy->warps));
    doc_free(legacy);
    remove("bone-only-test.vxa");
    doc_free(d); doc_free(loaded);
    if (argc == 1) remove(path);

    d = doc_new();
    assert(doc_save(d, "plain-rig-test.vxa"));
    FILE *f = fopen("plain-rig-test.vxa", "rb");
    u32 hdr[2];
    assert(f && fread(hdr, sizeof(*hdr), 2, f) == 2 && hdr[1] == 6);
    fclose(f); remove("plain-rig-test.vxa"); doc_free(d);
    puts("PASS: FK/IK, rest edits, safe reparent, Graphic switches, warp curves, evaluated target/corrective round trip, Undo, save/reopen and format compatibility");
    return 0;
}
