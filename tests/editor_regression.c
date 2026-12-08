#undef NDEBUG
#include <assert.h>

#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"
#include "app/app.h"

static void test_timeline_timing(void) {
    History h = {0};
    hist_bind(&h);
    Doc *d = doc_new();
    const int old_len = d->scene.len, old_a = d->loop_a, old_b = d->loop_b;
    const int old_version = d->version;

    // Pressing a ruler handle without changing it doesn't add an undo step.
    assert(!doc_set_timing(d, old_len, old_a, old_b, true));
    assert(d->version == old_version && arrlen(h.undo) == 0);

    // One drag can update the preview multiple times but creates only one undo entry.
    assert(doc_set_timing(d, 40, 4, 20, true));
    assert(doc_set_timing(d, 42, 4, 20, false));
    assert(d->scene.len == 42 && d->loop_a == 4 && d->loop_b == 20);
    assert(d->version != old_version && arrlen(h.undo) == 1);

    d = hist_undo(d);
    assert(d && d->scene.len == old_len && d->loop_a == old_a && d->loop_b == old_b);
    assert(arrlen(h.undo) == 0);
    d = hist_redo(d);
    assert(d && d->scene.len == 42 && d->loop_a == 4 && d->loop_b == 20);
    doc_free(d);
    hist_free(&h);
    hist_bind(NULL);
}

static void test_xfl_import(void) {
    const char *paths[] = {"project.xfl", "../xfl-audio/project.xfl"};
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        char warning[200] = {0};
        Doc *d = import_xfl(paths[i], warning, sizeof(warning));
        assert(d && d->w == 640 && d->h == 360 && d->scene.len == 24);
        assert(strstr(warning, "Audio was not imported"));
        doc_free(d);
    }
}

static void test_gradient(void) {
    Item it = {.kind = IT_FILL, .color = hex(0), .bx0 = 10, .by0 = 20, .bx1 = 110, .by1 = 70};
    fill_set_gradient(&it, GR_LINEAR, hex(0xffffff));
    assert(it.grad == GR_LINEAR && arrlen(it.stops) == 2);
    assert(fabsf(mat_ap(it.m, v2(-819.2f, 0)).x - 10) < 0.01f);
    Color mid = gradient_sample(it.stops, 2, 0.5f);
    assert(mid == hex(0x808080));
    int stop = gradient_add_stop(&it);
    assert(stop == 1 && it.stops[stop].c == mid && it.stops[stop].pos == 0.5f);
    assert(gradient_move_stop(&it, stop, 1.1f) && it.stops[stop].pos == 1);
    fill_set_gradient(&it, GR_RADIAL, hex(0));
    assert(it.grad == GR_RADIAL && arrlen(it.stops) == 3 && it.stops[stop].c == mid);
    assert(gradient_remove_stop(&it, stop) && !gradient_remove_stop(&it, 0));
    fill_set_gradient(&it, GR_NONE, 0);
    assert(!it.grad && !it.stops && it.color == hex(0));
    item_free(&it);
}

int main(void) {
    test_timeline_timing();
    puts("PASS: timeline edits mark dirty and undo/redo as one gesture");
    test_gradient();
    puts("PASS: gradient defaults, sampling, stop edits and type change");
    test_xfl_import();
    puts("PASS: XFL opens by bare and relative path and reports skipped audio");
    return 0;
}
