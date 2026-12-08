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

int main(void) {
    test_timeline_timing();
    puts("PASS: timeline edits mark dirty and undo/redo as one gesture");
    test_xfl_import();
    puts("PASS: XFL opens by bare and relative path and reports skipped audio");
    return 0;
}
