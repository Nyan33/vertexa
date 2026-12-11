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
#include "app/app.c"

// No window or GPU. Drive the actual production Text controller with its stage
// position and input buffer, while making UI drawing and clipboard headless.
Ui ui; Color THEME[TC_COUNT];
static int selected = -1;
static char clipboard[TEXT_CAP];
static const V2 pointer = {108, 72};
// Only the application boundary is stubbed: run the real close scan and save prompt.
static int answer, quit_count;
void sapp_quit(void) { quit_count++; }
void audio_stop(void) {}
bool audio_play(Doc *d,int frame) {return false;}
bool exporter_is_open(void) { return false; }
void library_forget(void) {}
void home_prepare(void) {}
void recent_add(const char *p) {}
void stage_view_get(float v[3],bool *fitted) {}
void stage_view_set(const float v[3],bool fitted) {}
bool plat_config_path(const char *file,char *out,int cap) {return false;}
bool plat_save_dialog(char*out,int cap,const char*desc,const char*ext,const char*name) {return false;}


FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }
void plat_remove(const char *path) { remove(path); }
bool plat_replace_file(const char *from, const char *to) { remove(to); return rename(from, to) == 0; }
Sound *sound_get(int id) { (void)id; return NULL; }
int sound_add(const char *name, const u8 *data, u32 size, char *err, int cap) {
    (void)name; (void)data; (void)size; (void)err; (void)cap; return 0;
}
void select_item_index_set(int i) { selected = i; }
void select_clear(void) { selected=-1; }
void st_invalidate(void) {}
V2 st_screen(V2 p) { return p; }
float ui_slider(UiId id,Rect r,float v,float lo,float hi) {return v;}
void dl_line(DrawList*d,V2 a,V2 b,float w,Color c) {}
void dl_tri(DrawList*d,V2 a,V2 b,V2 q,Color c) {}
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
UiResp ui_interact(UiId id, Rect r) { (void)id; (void)r; return (UiResp){.clicked=answer==1 && id==ui_id("ask-save")}; }
void ui_cursor(int c) { (void)c; }
bool ui_text_button(UiId id, Rect r, const char *label, bool on) { (void)r; (void)label; (void)on; return (answer==2 && id==ui_id("ask-drop")) || (answer==3 && id==ui_id("ask-cancel")); }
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
    text_stage_input(&(UiResp){0},rect(0,0,1200,800));
    ui.in.key_pressed[k] = false; ui.in.mods = 0;
}
static void type(int cp) { ui.in.chars[0] = cp; ui.in.nchars = 1; text_stage_input(&(UiResp){0},rect(0,0,1200,800)); }
static Item *first_text(void) { Drawing *dr = st_drawing(false); assert(arrlen(dr->items) == 1); return &dr->items[0]; }

// A closed angular glyph must retain its last real vertex as well as remove
// the duplicate closure. Revision 0 files stored visibly clipped text.
static void closed_glyph_and_legacy_load(const char *path) {
    Doc *d = doc_new();
    Drawing *dr = doc_drawing_for_edit(d, doc_active(d), 1);
    Item it = {.kind=IT_TEXT, .m={-1, .2f, .1f, 1, 150, 73}, .color=0xff4b2f6d};
    assert(text_rebuild(&it, "\xd0\x9d", TEXT_INTER_SEMIBOLD, 72));  // Cyrillic Н
    assert(arrlen(it.starts) == 1 && arrlen(it.poly) == 12);
    V2 final_corner = it.poly[11];

    // Save a structurally valid legacy payload with the bad cached contour.
    arrsetlen(it.poly, 11);
    arrput(dr->items, it);
    assert(doc_save(d, path));
    FILE *f = fopen(path, "r+b");
    assert(f && fseek(f, 0, SEEK_END) == 0);
    long n = ftell(f);
    assert(n > 0 && fseek(f, 0, SEEK_SET) == 0);
    u8 *bytes = malloc((size_t)n);
    assert(bytes && fread(bytes, 1, (size_t)n, f) == (size_t)n);
    const u8 header[] = {IT_TEXT, 0, 0, 0, 0, 0, 0, 1, 0x6d, 0x2f, 0x4b, 0xff};
    long at = -1;
    for (long j = 0; j <= n - (long)sizeof(header); j++) if (!memcmp(bytes+j, header, sizeof(header))) {
        assert(at < 0);
        at = j;
    }
    assert(at >= 0 && fseek(f, at+7, SEEK_SET) == 0 && fputc(0, f) == 0);
    assert(fclose(f) == 0);
    free(bytes);
    doc_free(d);
    char err[160];
    d = doc_load(path, err, sizeof(err));
    assert(d);
    dr = doc_drawing_at(d, doc_active(d), 1);
    assert(dr && arrlen(dr->items) == 1 && arrlen(dr->items[0].poly) == 12);
    assert(dr->items[0].poly[11].x == final_corner.x && dr->items[0].poly[11].y == final_corner.y);
    assert(strcmp(dr->items[0].text, "\xd0\x9d") == 0);
    doc_free(d);
}

static void quit_with_stage_text(const char *path) {
    for(int button=1;button<=4;button++) {
        Doc *d=doc_new(); DocTab tab={.doc=d,.saved_version=d->version};
        snprintf(d->path,sizeof(d->path),"%s",path);
        assert(doc_save(d,path));
        app.doc=d;app.tab=0;app.saved_version=d->version;arrput(app.tabs,&tab);
        hist_bind(&tab.hist);
        ui.in.mouse=pointer;
        text_tool(&(UiResp){.pressed=true});
        type(0x041d);type(0x043e);
        assert(text_editing() && !app_tab_modified(0));

        if(button==4) {
            keypress(SAPP_KEYCODE_ESCAPE,0);
            assert(app_quit_requested() && !ASK.open && !arrlen(st_drawing(false)->items));
        } else {
            assert(!app_quit_requested() && ASK.open && ASK.quitting && ASK.tab==0);
            assert(app_tab_modified(0) && !text_editing());
            assert(!strcmp(first_text()->text,"\xd0\x9d\xd0\xbe"));
            quit_count=0;answer=button;save_prompt();answer=0;
            assert(!ASK.open && quit_count==(button==3?0:1));
            if(button==3) assert(app_tab_modified(0) && !strcmp(first_text()->text,"\xd0\x9d\xd0\xbe"));
            else assert(!app_tab_modified(0));
            char err[160]; Doc* reopened=doc_load(path,err,sizeof(err));assert(reopened);
            Drawing *dr=doc_drawing_at(reopened,doc_active(reopened),1);
            if(button==1) assert(dr && arrlen(dr->items)==1 && !strcmp(dr->items[0].text,"\xd0\x9d\xd0\xbe"));
            else assert(!dr || !arrlen(dr->items));
            doc_free(reopened);
        }
        arrfree(app.tabs);hist_free(&tab.hist);hist_bind(NULL);doc_free(d);
        app.doc=NULL;app.tab=-1; ASK.open=ASK.quitting=false;
    }
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "editable-text-regression.vxa";
    char err[160];
    closed_glyph_and_legacy_load(path);
    app.doc = doc_new(); app.fill = 0xffc04020; app.alpha = 1;
    ui.w = 1200; ui.h = 800; ui.in.mouse = pointer;
    UiResp click = {.pressed = true};

    // Empty and canceled drafts never create drawings or Undo steps.
    text_tool(&click); assert(text_editing());
    type(' ');
    keypress(SAPP_KEYCODE_ESCAPE, 0); assert(!text_editing());
    assert(!arrlen(st_drawing(false)->items));
    assert(!hist_undo(app.doc));

    text_tool(&click); assert(text_editing());
    type('O'); type(0x0416);                // actual Cyrillic keyboard input
    keypress(SAPP_KEYCODE_ENTER, 0);
    snprintf(clipboard, sizeof(clipboard), "\xd0\xaf\r\n" "text");
    keypress(SAPP_KEYCODE_V, MOD_CTRL);     // Windows clipboard CRLF + UTF-8
    const Layer *pl=NULL; int pf=0;
    Drawing *preview=text_stage_preview(&pl,&pf);
    assert(pl==doc_active(app.doc) && pf==1 && preview && arrlen(preview->items)==1);
    assert(!arrlen(st_drawing(false)->items) && !hist_undo(app.doc));
    ui.in.mouse=v2(1400,12);ui.in.pressed[MB_LEFT]=true;
    assert(!text_stage_input(&(UiResp){0},rect(0,0,1200,800)));
    ui.in.pressed[MB_LEFT]=false;
    assert(!text_editing() && selected == 0);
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
    assert(text_editing());
    type('X');
    assert(strcmp(first_text()->text,original)==0);
    preview=text_stage_preview(&pl,&pf);
    assert(preview && strchr(preview->items[0].text,'X'));
    keypress(SAPP_KEYCODE_Z,MOD_CTRL);
    preview=text_stage_preview(&pl,&pf);
    assert(!strcmp(preview->items[0].text,original));
    keypress(SAPP_KEYCODE_Y,MOD_CTRL);
    preview=text_stage_preview(&pl,&pf);
    assert(strchr(preview->items[0].text,'X'));
    keypress(SAPP_KEYCODE_ESCAPE,0);
    assert(strcmp(first_text()->text,original)==0);
    text_tool(&click);
    assert(text_editing());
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
    doc_free(app.doc); hist_clear();
    quit_with_stage_text(path);
    remove(path);
    puts("Stage text: live draft, click-away, cancel, Cyrillic, clipboard, Undo/Redo, save + IK, quit prompt Save / Don't Save / Cancel passed.");
    return 0;
}
