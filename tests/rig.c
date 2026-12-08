#undef NDEBUG
#include <assert.h>

#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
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

int main(int argc, char **argv) {
    fk();
    ik_and_setup();
    switches();
    warp_regression();
    Doc *d = rig_demo_doc();
    assert(arrlen(d->bones) == 5 && arrlen(d->scene.layers) > 6);
    RigMatrix pose[RIG_MAX_BONES+1], copy[RIG_MAX_BONES+1];
    rig_evaluate(d, 18, pose);
    const char *path = argc > 1 ? argv[1] : "mika-rig-test.vxa";
    assert(doc_save(d, path));
    char err[160];
    Doc *loaded = doc_load(path, err, sizeof(err));
    assert(loaded && arrlen(loaded->bones) == 5 && loaded->scene.len == 48);
    verify_demo_symbols(loaded);
    Warp *warp=warp_find(loaded,doc_active(loaded)->id);
    assert(warp && warp_has_key(warp,18));
    near(warp_at(warp,18).offset[8].x,23);
    rig_evaluate(loaded, 18, copy);
    for (int i = 0; i <= 5; i++) assert(mat_eq(copy[i].delta, pose[i].delta));
    for (int i = 0; i < arrlen(d->scene.layers); i++) assert(d->scene.layers[i].rig_bone == loaded->scene.layers[i].rig_bone);
    assert(rig_layer_bone(&loaded->scene, doc_active(loaded), 5) > 0);
    assert(warp_delete(loaded,warp->layer));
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
    puts("PASS: FK/IK, rest edits, safe reparent, Graphic switches, warp curves, Undo, save/reopen and format compatibility");
    return 0;
}
