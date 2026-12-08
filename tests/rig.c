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

int main(int argc, char **argv) {
    fk();
    Doc *d = rig_demo_doc();
    assert(arrlen(d->bones) == 5 && arrlen(d->scene.layers) > 6);
    RigMatrix pose[RIG_MAX_BONES+1], copy[RIG_MAX_BONES+1];
    rig_evaluate(d, 18, pose);
    const char *path = argc > 1 ? argv[1] : "mika-rig-test.vxa";
    assert(doc_save(d, path));
    char err[160];
    Doc *loaded = doc_load(path, err, sizeof(err));
    assert(loaded && arrlen(loaded->bones) == 5 && loaded->scene.len == 48);
    rig_evaluate(loaded, 18, copy);
    for (int i = 0; i <= 5; i++) assert(mat_eq(copy[i].delta, pose[i].delta));
    for (int i = 0; i < arrlen(d->scene.layers); i++) assert(d->scene.layers[i].rig_bone == loaded->scene.layers[i].rig_bone);
    assert(rig_layer_bone(&loaded->scene, doc_active(loaded), 5) > 0);
    doc_free(d); doc_free(loaded);
    if (argc == 1) remove(path);

    d = doc_new();
    assert(doc_save(d, "plain-rig-test.vxa"));
    FILE *f = fopen("plain-rig-test.vxa", "rb");
    u32 hdr[2];
    assert(f && fread(hdr, sizeof(*hdr), 2, f) == 2 && hdr[1] == 6);
    fclose(f); remove("plain-rig-test.vxa"); doc_free(d);
    puts("PASS: bone hierarchy, interpolation, undo, demo save/reopen and unrigged format compatibility");
    return 0;
}
