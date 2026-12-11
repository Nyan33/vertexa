#undef NDEBUG
#include <assert.h>

#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#define STB_RECT_PACK_IMPLEMENTATION
#include "stb/stb_rect_pack.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"
#include "app/app.h"
#include "doc/text.h"
#include "platform/platform.h"
#include "sokol/sokol_app.h"

// No window or GPU. Drive the actual production Text controller with its stage
// position and input buffer, while making UI drawing and clipboard headless.
App app; Ui ui; Color THEME[TC_COUNT];
static int selected = -1;
static char clipboard[TEXT_CAP];
static const V2 pointer = {108, 72};

FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }
void plat_remove(const char *path) { remove(path); }
bool plat_replace_file(const char *from, const char *to) { remove(to); return rename(from, to) == 0; }
Sound *sound_get(int id) { (void)id; return NULL; }
int sound_add(const char *name, const u8 *data, u32 size, char *err, int cap) {
    (void)name; (void)data; (void)size; (void)err; (void)cap; return 0;
}
void app_toast(const char *fmt, ...) { (void)fmt; }
void app_play(bool on) { app.playing = on; }
void app_commit(void) { hist_commit(app.doc); }
void select_item_index_set(int i) { selected = i; }
const char *st_cannot_edit(void) { return doc_locked(app.doc, doc_active(app.doc)) ? "Locked" : NULL; }
float st_unit(void) { return 1; }
V2 st_local(V2 p) { return p; }
Drawing *st_drawing(bool create) {
    Doc *d = app.doc; Layer *l = doc_active(d);
    return create ? doc_drawing_for_edit(d, l, doc_tl(d)->frame) : doc_drawing_at(d, l, doc_tl(d)->frame);
}
void sapp_set_clipboard_string(const char *s) { snprintf(clipboard, sizeof(clipboard), "%s", s); }
const char *sapp_get_clipboard_string(void) { return clipboard; }
UiId ui_id(const char *s) { UiId id = 1; while (*s) id = id * 31 + (u8)*s++; return id; }
void ui_close_popup(void) { ui.popup = 0; }
void ui_overlay(bool on) { ui.in_overlay = on; }
UiResp ui_interact(UiId id, Rect r) { (void)id; (void)r; return (UiResp){0}; }
void ui_cursor(int c) { (void)c; }
bool ui_text_button(UiId id, Rect r, const char *label, bool on) { (void)id; (void)r; (void)label; (void)on; return false; }
bool ui_text_field(UiId id, Rect r, char *buf, int cap, const char *prefix) {
    (void)id; (void)r; (void)buf; (void)cap; (void)prefix; return false;
}
int ui_dropdown(UiId id, Rect r, const char **items, int n, int sel) {
    (void)id; (void)r; (void)items; (void)n; return sel;
}
float font_width(FontId f, const char *s) { (void)f; return (float)strlen(s) * 5; }
void font_draw_in(DrawList *d, FontId f, Rect r, int a, const char *s, Color c) {
    (void)d; (void)f; (void)r; (void)a; (void)s; (void)c;
}
void dl_rect(DrawList *d, Rect r, Color c) { (void)d; (void)r; (void)c; }
void dl_rrect(DrawList *d, Rect r, float rad, Color c) { (void)d; (void)r; (void)rad; (void)c; }
void dl_rrect_border(DrawList *d, Rect r, float rad, float w, Color c) { (void)w; dl_rrect(d,r,rad,c); }
void dl_shadow(DrawList *d, Rect r, float rad, float blur, Color c) { (void)blur; dl_rrect(d,r,rad,c); }
void dl_push_clip(DrawList *d, Rect r) { (void)d; (void)r; }
void dl_pop_clip(DrawList *d) { (void)d; }

static void keypress(int k, int mods) {
    ui.in.key_pressed[k] = true; ui.in.mods = mods;
    text_window();
    ui.in.key_pressed[k] = false; ui.in.mods = 0;
}
static void type(int cp) { ui.in.chars[0] = cp; ui.in.nchars = 1; text_window(); }
static Item *first_text(void) { Drawing *dr = st_drawing(false); assert(arrlen(dr->items) == 1); return &dr->items[0]; }

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "editable-text-regression.vxa";
    char err[160];
    app.doc = doc_new(); app.fill = 0xffc04020; app.alpha = 1;
    ui.w = 1200; ui.h = 800; ui.in.mouse = pointer;
    UiResp click = {.pressed = true};

    // Empty and canceled drafts never create drawings or Undo steps.
    text_tool(&click); assert(text_window_open());
    type(' ');
    keypress(SAPP_KEYCODE_ENTER, MOD_CTRL); assert(text_window_open());
    keypress(SAPP_KEYCODE_ESCAPE, 0); assert(!text_window_open());
    assert(!arrlen(st_drawing(false)->items));
    assert(!hist_undo(app.doc));

    text_tool(&click); assert(text_window_open());
    type('O'); type(0x0416);                // actual Cyrillic keyboard input
    keypress(SAPP_KEYCODE_ENTER, 0);
    snprintf(clipboard, sizeof(clipboard), "\xd0\xaf\r\n" "text");
    keypress(SAPP_KEYCODE_V, MOD_CTRL);     // Windows clipboard CRLF + UTF-8
    keypress(SAPP_KEYCODE_ENTER, MOD_CTRL);
    assert(!text_window_open() && selected == 0);
    Item *it = first_text();
    const char *original = "O\xd0\x96\n\xd0\xaf\ntext";
    assert(it->kind == IT_TEXT && strcmp(it->text, original) == 0);
    assert(it->text_size == 48 && it->color == app.fill && it->m.tx == pointer.x && it->m.ty == pointer.y);
    assert(arrlen(it->starts) >= 8 && it->by1 - it->by0 > it->text_size);
    Item copy = item_copy(it);
    assert(copy.text != it->text && copy.starts != it->starts && strcmp(copy.text, it->text) == 0);
    item_free(&copy);

    // Reopen by clicking the object, edit its UTF-8 safely, Undo and Redo.
    ui.in.mouse = v2((it->bx0 + it->bx1) / 2, (it->by0 + it->by1) / 2);
    text_tool(&click);
    assert(text_window_open());
    keypress(SAPP_KEYCODE_A, MOD_CTRL);
    type(0x042e);
    type(0x0401);
    keypress(SAPP_KEYCODE_BACKSPACE, 0);
    keypress(SAPP_KEYCODE_ENTER, MOD_CTRL);
    assert(strcmp(first_text()->text, "\xd0\xae") == 0);
    app.doc = hist_undo(app.doc);
    assert(strcmp(first_text()->text, original) == 0);
    app.doc = hist_redo(app.doc);
    assert(strcmp(first_text()->text, "\xd0\xae") == 0);
    assert(doc_save(app.doc, path));
    FILE *f = fopen(path, "rb"); u32 hdr[2]; assert(f && fread(hdr, 4, 2, f) == 2 && hdr[1] == 10); fclose(f);
    Doc *loaded = doc_load(path, err, sizeof(err));
    assert(loaded && !arrlen(loaded->bones) && !arrlen(loaded->warps));
    doc_free(app.doc); app.doc = loaded;
    it = first_text();
    assert(it->text_size == 48 && strcmp(it->text, "\xd0\xae") == 0);
    assert(it->bx0 > pointer.x && it->by0 > pointer.y && it->color == app.fill);

    // Text + live IK trailer in the same project.
    int a = rig_add_bone(loaded, 0, v2(0,0), v2(10,0));
    int b = rig_add_bone(loaded, a, v2(10,0), v2(20,0));
    assert(rig_target_put(loaded, b, (RigTargetKey){.frame=1,.position=v2(14,3),.enabled=true}));
    assert(doc_save(loaded, path));
    loaded = doc_load(path, err, sizeof(err));
    assert(loaded && arrlen(loaded->bones) == 2 && arrlen(loaded->bones[1].targets) == 1);
    doc_free(loaded);
    doc_free(app.doc); hist_clear(); remove(path);
    puts("Editable text regressions passed.");
    return 0;
}
