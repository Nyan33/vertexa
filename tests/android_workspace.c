// Host GLES integration test. Route UI presses and registered pen samples to
// app_frame, and submit every frame (including transitions) through Sokol.
// This does not emulate Android MotionEvent, SAF, native audio or lifecycle.
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <assert.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SOKOL_GFX_IMPL
#include "sokol/sokol_gfx.h"
#undef SOKOL_GFX_IMPL
#define SOKOL_TIME_IMPL
#include "sokol/sokol_time.h"
#include "sokol/sokol_log.h"
#define SOKOL_DUMMY_BACKEND
#define SOKOL_AUDIO_IMPL
#include "sokol/sokol_audio.h"
#undef SOKOL_DUMMY_BACKEND
#define STB_RECT_PACK_IMPLEMENTATION
#include "stb/stb_rect_pack.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION

#include "app/android_workspace.h"
#include "sokol/sokol_app.h"
#include "platform/android_input.h"
#include "render/scene.h"

static const char *storage;
static PenHandler pen;
static int opens, exports;
static int w = 360, h = 800;

void slog_func(const char *tag, uint32_t level, uint32_t id, const char *msg,
               uint32_t line, const char *file, void *data) {
    fprintf(stderr, "%s[%u]: %s\n", tag, id, msg ? msg : "");
    assert(level > 1);
}
void vx_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}
void plat_pen_handler(PenHandler handler) { pen = handler; }
bool plat_pen_in_range(void) { return false; }
bool plat_pen_contact(void) { return false; }
bool plat_pen_eraser(void) { return false; }
bool plat_pen_logging(void) { return false; }
void plat_pen_log(const char *fmt, ...) {}
bool plat_config_path(const char *name, char *out, int cap) {
    return snprintf(out, cap, "%s/%s", storage, name) < cap;
}
FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }
bool plat_replace_file(const char *from, const char *to) { return rename(from, to) == 0; }
void plat_remove(const char *path) { unlink(path); }
bool plat_mkdirs(const char *path) { mkdir(path, 0700); return access(path, F_OK) == 0; }
bool plat_pick_folder(char *out, int n, const char *title) { return false; }
void plat_close(void) { assert(!"unexpected quit"); }
void plat_open_folder(const char *path) {}
int plat_list_files(const char *dir, const char *pattern, char (*names)[128], int cap) { return 0; }
int plat_count_files(const char *dir, const char *pattern) { return 0; }
void vx_android_export_copy(void) { exports++; }
bool plat_open_dialog(char *out, int n, const char *desc, const char *patterns) {
    assert(strstr(patterns, "*.vxa")); opens++; return false;
}
bool plat_save_dialog(char *out, int n, const char *desc, const char *ext, const char *name) {
    assert(!strcmp(ext, "vxa")); return plat_config_path("Phone.vxa", out, n);
}
int audio_decode(const unsigned char *data, unsigned size, float **out, int *rate) { return 0; }
Doc *import_xfl(const char *path, char *msg, int cap) { return NULL; }
bool import_sut(const char *path, char *msg, int cap) { return false; }
const char *sapp_get_clipboard_string(void) { return ""; }
void sapp_set_clipboard_string(const char *s) {}

static void tick(void) {
    ui_begin(w, h, 1, 1.0 / 60);
    frame_picker_begin();
    app_frame();
    ui_end();
    assert(arrlen(ui.base.clips) == 1 && arrlen(ui.over.clips) == 1);

    static DrawList *lists[8192];
    scene_frame_start();
    int n = stage_lists(lists, 4000);
    n += export_lists(lists + n, 2000);
    n += frame_picker_lists(lists + n, 190);
    lists[n++] = &ui.base;
    lists[n++] = &ui.over;
    gfx_upload(lists, n);
    stage_render();
    export_render();
    frame_picker_render();
    export_after_render();
    sg_swapchain window = {.width=w, .height=h, .sample_count=1, .color_format=SG_PIXELFORMAT_RGBA8,
                           .depth_format=SG_PIXELFORMAT_NONE};
    sg_begin_pass(&(sg_pass){.swapchain=window});
    gfx_draw(&ui.base, gfx_swapchain_pipes(), w, h);
    gfx_draw(&ui.over, gfx_swapchain_pipes(), w, h);
    sg_end_pass();
    sg_commit();
    assert(glGetError() == GL_NO_ERROR);
    ui.in.pressed[0] = ui.in.released[0] = false;
}

static void tap(float x, float y) {
    ui.in.prev = ui.in.mouse; ui.in.mouse = v2(x, y); ui.in.mouse_inside = true;
    ui.in.down[0] = ui.in.pressed[0] = true; tick();
    ui.in.down[0] = false; ui.in.released[0] = true; tick();
    tick(); // layout after a navigation or save/close
}

static void tap_between_frames(float x, float y) {
    ui.in.prev = ui.in.mouse; ui.in.mouse = v2(x, y); ui.in.mouse_inside = true;
    ui.in.down[0] = false;
    ui.in.pressed[0] = ui.in.released[0] = true;
    tick();
}

// Drag beginning over a tappable control. Android sends the same primary
// pointer flags/samples to app_frame, including a batch arriving before draw.
static void swipe(float x, float from, float to, bool batch) {
    ui.in.prev = ui.in.mouse; ui.in.mouse = v2(x, from); ui.in.mouse_inside = true;
    ui.in.down[0] = ui.in.pressed[0] = true;
    ui.left_press_event = true; ui.left_press_sample = 0; ui.left_press_pos = ui.in.mouse;
    if (!batch) { tick(); ui.left_press_event = false; }
    for (int i = 1; i <= 4; i++) {
        ui.in.prev = ui.in.mouse;
        ui.in.mouse = v2(x, from + (to - from) * i / 4);
        ui.msamples[ui.nmsamples++] = ui.in.mouse;
        if (!batch) { tick(); ui.nmsamples = 0; }
    }
    ui.in.down[0] = false; ui.in.released[0] = true;
    ui.left_release_event = true; ui.left_release_sample = ui.nmsamples;
    tick();
    ui.left_press_event = ui.left_release_event = false;
    ui.nmsamples = 0;
    tick();
}

// Inspect the dark half of the two-tone cursor that was really submitted
// to the overlay's draw list. A selection/swatches use different colors.
static float contact_ring_radius(void) {
    for (ptrdiff_t i = 0; i < arrlen(ui.over.v); i++) {
        const Vtx *v = &ui.over.v[i];
        if (v->k[0] == K_RRECT && v->p[3] == 1 && v->col == hexa(0x000000, 0xcc)) return v->p[0];
    }
    return 0;
}

static void cursor_contact(void) {
    float size = app.brush_size, erase_size = app.eraser_size;
    bool pressure = app.brush_pressure;
    Curve curve = app.curve;
    app.brush_size = 100;
    app.eraser_size = 40;
    app.brush_pressure = true;
    app.curve = (Curve){2, {0, 1}, {0, 1}};
    Rect r = stage_rect();
    PenSample p = {r.x + r.w/2, r.y + r.h/2, .15f, 0, false};
    ui.in.mouse = v2(p.x, p.y);
    ui.in.mouse_inside = true;
    tick();
    assert(contact_ring_radius() == 0); // touch position or stylus hover alone
    assert(pen(PEN_DOWN, &p)); tick();
    float thin = contact_ring_radius();
    assert(thin > 0);
    p.pressure = .98f;
    for (int i = 0; i < 10; i++) { p.x += 3; assert(pen(PEN_MOVE, &p)); }
    tick();
    assert(contact_ring_radius() > thin + 1);
    assert(pen(PEN_UP, NULL)); tick();
    assert(contact_ring_radius() == 0); // drawing doesn't imply hover afterwards
    app_undo();

    p.eraser = true;
    assert(app.tool == 'B' && pen(PEN_DOWN, &p)); tick();
    float inverted = contact_ring_radius();
    assert(inverted >= 2); // hardware eraser while Brush is still selected
    vx_android_drop_pen();
    // Two-finger navigation discards the provisional contact before moving.
    vx_android_navigate(p.x, p.y, 1, 2, 1.03f); tick();
    assert(contact_ring_radius() == 0 && !stage_pen_active());
    stage_fit();
    tick();
    app.brush_size = size; app.eraser_size = erase_size;
    app.brush_pressure = pressure; app.curve = curve;
}

static void back(void) {
    // The NativeActivity bridge delivers Android Back as Esc while modal.
    ui.in.key_pressed[SAPP_KEYCODE_ESCAPE] = true;
    tick();
    ui.in.key_pressed[SAPP_KEYCODE_ESCAPE] = false;
    tick();
}
static int drawing_items(void) {
    Drawing *d = st_drawing(false);
    return d ? (int)arrlen(d->items) : 0;
}

static void smart_shape_contact(void) {
    Rect stage = stage_rect();
    int x = (int)stage.x + 56, y = (int)(stage.y + stage.h / 2);
    u8 freehand[16][100][4], snapped[16][100][4];
    int original = drawing_items();
    float saved_size = app.brush_size;
    bool saved_fixed = app.size_fixed;
    assert(app.smart_shape && app.tool == 'B');
    app.brush_size = 8; app.size_fixed = true;
    PenSample p = {.x=x,.y=y,.pressure=.22f};
    assert(pen(PEN_DOWN, &p));
    for (int i = 1; i < 26; i++) {
        p.x = x + i * 6; p.y = y + 1.65f * sinf(i * .49f);
        p.pressure = .22f + .029f * i;
        assert(pen(PEN_MOVE, &p));
    }
    tick();
    glReadPixels(x+12, h-y-8, 100, 16, GL_RGBA, GL_UNSIGNED_BYTE, freehand);
    struct timespec held = {.tv_nsec=535000000};
    while (nanosleep(&held, &held) != 0) {}
    tick(); // same app_frame/Stage passes, intentionally no additional pen packet
    glReadPixels(x+12, h-y-8, 100, 16, GL_RGBA, GL_UNSIGNED_BYTE, snapped);
    assert(memcmp(snapped, freehand, sizeof(snapped)) != 0);
    assert(drawing_items() == original && contact_ring_radius() > 0);
    assert(pen(PEN_UP, NULL)); tick();
    Item *it = &st_drawing(false)->items[original];
    assert(drawing_items() == original + 1 && (it->flags & ITF_LINEAR));
    assert(arrlast(it->pts).r > it->pts[0].r);
    assert(contact_ring_radius() == 0);
    app_undo(); tick();
    assert(drawing_items() == original);

    // A canceled held shape must not return as ink or as an undo history item.
    p.x = x; p.y = y;
    assert(pen(PEN_DOWN, &p));
    p.x += 100; assert(pen(PEN_MOVE, &p));
    held = (struct timespec){.tv_nsec=535000000};
    while (nanosleep(&held, &held) != 0) {}
    tick();
    vx_android_drop_pen(); vx_android_navigate(p.x,p.y,1,1,1.02f); tick();
    assert(!stage_pen_active() && contact_ring_radius() == 0 && drawing_items() == original);
    stage_fit(); tick();
    app.brush_size = saved_size; app.size_fixed = saved_fixed;
}

static void drag_hold(void) {
    struct timespec held = {.tv_nsec=580000000};
    while (nanosleep(&held, &held) != 0) {}
    tick();
}

static V2 saved_tip(const Item *it) {
    const SPt *p = &arrlast(it->pts);
    return st_screen(v2(p->x, p->y));
}

static bool ink_at(float x, float y) {
    u8 p[4];
    glReadPixels((int)roundf(x), h - 1 - (int)roundf(y), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    return p[0] < 180 && p[1] < 180 && p[2] < 180;
}

static void smart_shape_drag_contact(void) {
    Rect stage = stage_rect();
    float x = stage.x + 50, y = stage.y + stage.h / 2 - 46;
    int original = drawing_items();
    float brush_size = app.brush_size;
    bool fixed = app.size_fixed;
    Color fill = app.fill;
    assert(app.smart_shape && app.tool == 'B');
    app.brush_size = 8; app.size_fixed = true; app.fill = hex(0x141414);

    // Stay on the same contact after snap. Shorten first, then rotate and
    // extend; verify the visible preview changed before anything was saved.
    PenSample p = {.x=x, .y=y, .pressure=.24f, .touch=true};
    assert(pen(PEN_DOWN, &p));
    for (int i = 1; i <= 20; i++) {
        p.x = x + i * 5; p.y = y + .85f * sinf(i*.63f); p.pressure = .24f + i*.035f;
        assert(pen(PEN_MOVE, &p));
    }
    drag_hold();
    assert(drawing_items() == original && ink_at(x+85,y));
    p.x = x + 61; p.y = y; p.pressure = .04f;
    assert(pen(PEN_MOVE, &p)); tick();
    assert(!ink_at(x+85,y) && ink_at(x+51,y));
    p.x = x + 155; p.y = y + 30;
    assert(pen(PEN_MOVE, &p)); tick();
    assert(ink_at(x+136,y+26) && drawing_items() == original);
    PenSample roll = p; roll.x += 7; roll.y += 6;
    assert(pen(PEN_UP, &roll)); tick();
    Item *it = &st_drawing(false)->items[original];
    V2 tip = saved_tip(it), start = st_screen(v2(it->pts[0].x,it->pts[0].y));
    assert(drawing_items() == original+1 && (it->flags & ITF_LINEAR) && !(it->flags & ITF_CLOSED));
    assert(fabsf(tip.x - p.x) < 3 && fabsf(tip.y - p.y) < 3);
    assert(fabsf(start.x - x) < 3 && fabsf(start.y - y) < 3);
    assert(arrlast(it->pts).r > it->pts[0].r); // no pressure from the drag
    app_undo(); tick(); assert(drawing_items() == original);

    // Closed rectangle: original center and aspect survive a 1.4× scale
    // and a turn while held. The same geometry is written on lift.
    V2 c = v2(stage.x + stage.w*.5f, stage.y + stage.h*.5f + 36);
    V2 corner[5] = {{-42,-26},{42,-26},{42,26},{-42,26},{-42,-26}};
    p = (PenSample){.x=c.x+corner[0].x,.y=c.y+corner[0].y,.pressure=1,.touch=true};
    assert(pen(PEN_DOWN, &p));
    for (int i = 0; i < 4; i++) for (int j = 1; j <= 15; j++) {
        p.x = c.x + lerpf(corner[i].x,corner[i+1].x,j/15.f);
        p.y = c.y + lerpf(corner[i].y,corner[i+1].y,j/15.f);
        assert(pen(PEN_MOVE,&p));
    }
    drag_hold();
    const float cs = cosf(.32f)*1.4f, sn = sinf(.32f)*1.4f;
    p.x = c.x + corner[0].x*cs - corner[0].y*sn;
    p.y = c.y + corner[0].x*sn + corner[0].y*cs;
    assert(pen(PEN_MOVE,&p)); tick();
    assert(drawing_items() == original);
    assert(pen(PEN_UP,NULL)); tick();
    it = &st_drawing(false)->items[original];
    assert(drawing_items() == original+1 && (it->flags & (ITF_LINEAR|ITF_CLOSED)) == (ITF_LINEAR|ITF_CLOSED));
    float l = INFINITY, t = INFINITY, r = -INFINITY, b = -INFINITY;
    for (int i = 0; i < arrlen(it->pts); ++i) {
        V2 at = st_screen(v2(it->pts[i].x,it->pts[i].y));
        l=MIN(l,at.x); t=MIN(t,at.y); r=MAX(r,at.x); b=MAX(b,at.y);
    }
    assert(fabsf((l+r)*.5f-c.x) < 3 && fabsf((t+b)*.5f-c.y) < 3);
    assert(fabsf((r-l) - (84*cs + 52*sn)) < 7 && fabsf((b-t) - (84*sn + 52*cs)) < 7);
    app_undo(); tick(); assert(drawing_items() == original);

    // Open arc: move the same tip back and forward around the fitted
    // radius. An untouched start and a circular endpoint are committed.
    c.y -= 36;
    const float radius = 52, from = -1.32f, until = 1.13f;
    p = (PenSample){.x=c.x+radius*cosf(from),.y=c.y+radius*sinf(from),.pressure=.8f,.touch=true};
    assert(pen(PEN_DOWN,&p));
    for (int i = 1; i <= 54; i++) {
        float a = lerpf(from,until,i/54.f);
        p.x = c.x+radius*cosf(a); p.y = c.y+radius*sinf(a);
        assert(pen(PEN_MOVE,&p));
    }
    drag_hold();
    float a = .35f;
    p.x = c.x+radius*cosf(a); p.y = c.y+radius*sinf(a);
    assert(pen(PEN_MOVE,&p)); tick();
    assert(!ink_at(c.x+radius*cosf(.95f),c.y+radius*sinf(.95f)));
    a = 1.83f;
    p.x = c.x+radius*cosf(a); p.y = c.y+radius*sinf(a);
    assert(pen(PEN_MOVE,&p)); tick();
    assert(ink_at(c.x+radius*cosf(1.55f),c.y+radius*sinf(1.55f)));
    for (int i = 1; i <= 8; ++i) {
        float a = lerpf(1.83f,3.33f,i/8.f);
        p.x = c.x+radius*cosf(a); p.y = c.y+radius*sinf(a);
        assert(pen(PEN_MOVE,&p));
    }
    tick();
    assert(ink_at(c.x+radius*cosf(3.19f),c.y+radius*sinf(3.19f)));
    assert(pen(PEN_UP,NULL)); tick();
    it = &st_drawing(false)->items[original];
    tip = saved_tip(it); start = st_screen(v2(it->pts[0].x,it->pts[0].y));
    assert(drawing_items() == original+1 && (it->flags & ITF_LINEAR) && !(it->flags & ITF_CLOSED));
    assert(hypotf(tip.x-p.x,tip.y-p.y) < 4);
    assert(hypotf(start.x-c.x-radius*cosf(from),start.y-c.y-radius*sinf(from)) < 4);
    app_undo(); tick(); assert(drawing_items() == original);

    // Pinch/cancel may interrupt the adjusted preview without inserting ink.
    p = (PenSample){.x=x,.y=y,.pressure=1,.touch=true};
    assert(pen(PEN_DOWN,&p));
    for (int i = 1; i <= 20; ++i) { p.x = x + i*5; assert(pen(PEN_MOVE,&p)); }
    drag_hold();
    p.x += 35; assert(pen(PEN_MOVE,&p)); tick();
    vx_android_drop_pen(); vx_android_navigate(p.x,p.y,1,1,1.02f); tick();
    assert(!stage_pen_active() && drawing_items() == original);
    stage_fit(); tick();
    app.brush_size = brush_size; app.size_fixed = fixed; app.fill = fill;
}

static void stroke(void) {
    Rect r = stage_rect();
    PenSample p = {r.x + r.w/2, r.y + r.h/2, .8f, 0, false};
    assert(pen(PEN_DOWN, &p));
    for (int i = 0; i < 16; i++) { p.x += 2; assert(pen(PEN_MOVE, &p)); }
    assert(pen(PEN_UP, NULL));
    tick();
}

// Check the interior of the first Recent card. Its tiny preview must show
// both paper and the stage's center line, not a file icon or blank scratch tab.
static void recent_preview(int x, int y) {
    u8 p[20][50][4];
    glReadPixels(x, h-y-20, 50, 20, GL_RGBA, GL_UNSIGNED_BYTE, p);
    int paper = 0, ink = 0;
    for (int i = 0; i < 20; i++) for (int j = 0; j < 50; j++) {
        if (p[i][j][0] > 245) paper++;
        if (p[i][j][0] < 210) ink++;
    }
    assert(paper > 900 && ink > 3);
}

static bool theme_file_has(const char *text) {
    char path[1024], content[8192];
    assert(plat_config_path("themes.txt", path, sizeof(path)));
    FILE *f = fopen(path, "rb"); assert(f);
    size_t n = fread(content, 1, sizeof(content) - 1, f);
    fclose(f); content[n] = 0;
    return strstr(content, text) != NULL;
}

static void exercise_custom_theme(void) {
    // All operations are ordinary taps in the minimum Android viewport.
    assert(w == 320 && h == 280 && !app.settings);
    Color previous = C_AC, background = C_BG, art = app.fill;
    tap(220,24); tap(250,82); assert(app.settings);  // editor gear > Theme
    tap(81,244);  // New theme, an independent copy of the active preset
    swipe(108,150,102,false); // Window moves to the first visible row
    tap(110,92); tap_between_frames(209,154); tap_between_frames(160,154);
    tap(250,244); // Done, with the role list's scroll position intact
    swipe(108,102,150,true); // Back to Accent without opening a different role
    tap(110,92);  // Accent
    tap_between_frames(209,154); tap_between_frames(160,154);
    assert(C_AC == previous && app.fill == art);  // draft stays separate from the UI and brush
    tap(250,244); tap(250,244);  // Done > Save
    Color saved = C_AC;
    assert(saved != previous && C_BG != background && app.fill == art);
    assert(theme_file_has("@Custom\t") && theme_file_has("\nCustom\t"));
    THEME[TC_AC] = previous;
    settings_load();
    assert(C_AC == saved);

    tap(270,184);  // Edit Custom, automatically scrolled into view
    tap(110,92); tap(160,111); tap(154,140);  // change Accent
    tap(75,244);   // Reset color
    tap(250,244); tap(250,244);  // Done > Save
    assert(C_AC == saved);

    tap(81,244); tap(250,244);   // another copy > Save
    assert(theme_file_has("@Custom 2\t") && theme_file_has("\nCustom 2\t"));
    tap(270,184);  // Edit Custom 2
    tap(110,92); tap(208,154); tap(149,140);
    back(); back();  // Color -> draft roles -> presets: discard unsaved edit
    assert(app.settings && C_AC == saved);

    tap(270,184); tap(45,244); // edit > trash
    tap(70,244);              // Cancel delete
    assert(theme_file_has("\nCustom 2\t") && C_AC == saved);
    tap(45,244); tap(250,244); // Confirm delete of active Custom 2
    assert(!theme_file_has("Custom 2\t") && C_AC == previous);
    assert(theme_file_has("\nCustom\t") && theme_file_has("@Graphite\t"));

    // Reapply the remaining preset, then prove a built-in was not modified.
    tap(120,184); assert(C_AC == saved);
    swipe(120,120,210,false); tap(120,136); assert(C_AC == previous);
    assert(app.fill == art);
    back(); assert(!app.settings);
}

static void exercise_scroll_lists(void) {
    w = 360; h = 800; tick();
    tap(95,125); assert(!app.home);
    Doc *d = app.doc;
    int original_layer = doc_active(d)->id;
    for (int i = 0; i < 13; i++) doc_add_layer(d, LT_VECTOR, "Swipe layer");
    int first_layer = doc_tl(d)->layers[0].id;
    int last_layer = doc_tl(d)->layers[13].id;
    int last_symbol = 0;
    for (int i = 0; i < 20; i++) last_symbol = doc_add_symbol(d, "Swipe symbol", 0);
    int current_preset = app.preset;
    for (int i = 0; i < 18; i++) {
        BrushPreset preset = app.presets[0];
        snprintf(preset.name, sizeof(preset.name), "Swipe brush %d", i);
        arrput(app.presets, preset);
    }
    tick();

    // Overflowing timeline: quick strokes scroll rather than reorder,
    // change the active layer, or scrub the frame grid.
    int frame = doc_tl(d)->frame;
    for (int i = 0; i < 8; i++) swipe(55,785,737,i % 2);
    assert(doc_active(d)->id == original_layer && doc_tl(d)->frame == frame);
    assert(doc_tl(d)->layers[0].id == first_layer && doc_tl(d)->layers[13].id == last_layer);
    tap(54,787);
    assert(doc_active(d)->id == last_layer);
    for (int i = 0; i < 8; i++) swipe(55,742,790,i % 2);
    tap(54,746);
    assert(doc_active(d)->id == first_layer);

    tap(w-24,24); assert(android_sheet_open());
    for (int i = 0; i < 3; i++) swipe(55,737,485,i % 2);
    int selected = 0;
    assert(library_selection(&selected, 1) == 0);
    tap(54,779);
    assert(library_selection(&selected, 1) == 1 && selected == last_symbol);
    tap(w-24,h-490+22); assert(!android_sheet_open());

    if (app.tool != 'B') tap(24,h-162);
    tap(24,h-162); assert(android_sheet_open());
    for (int i = 0; i < 4; i++) swipe(55,735,462,i % 2);
    assert(app.preset == current_preset);
    tap(57,775); assert(app.preset == arrlen(app.presets) - 1);
    tap(w-24,h-490+22); assert(!android_sheet_open());
}

static void exercise(void) {
    app_init(); stage_init(); app_close_tab(0); tick();
    assert(app.home);
    tap(314,48); assert(app.settings && app_modal());
    back(); assert(!app.settings && app.home);
    tap(100,185); tap(190,389);  // Custom
    assert(ui.popup == ui_id("size-pad"));
    tap(65,345); tap(175,345); tap(275,345); tap(275,495); // 123, Done
    tap(95,125); assert(!app.home && app.doc->w == 123);
    tap(24,24); assert(app.home);
    tap(100,185); tap(100,255);  // FNF character
    tap(266,125); assert(opens == 1);
    tap(95,125); assert(!app.home && app.doc->w == 1280);
    cursor_contact();
    stroke(); assert(arrlen(st_drawing(false)->items) == 1);
    int base_layer = doc_active(app.doc)->id;
    const u32 version = app.doc->version;
    tap(112,h-115);  // protection: the last layer cannot be deleted
    assert(!ui.popup && arrlen(app.doc->scene.layers) == 1 && app.doc->version == version);
    tap(69,h-115); assert(arrlen(app.doc->scene.layers) == 2);
    int upper = doc_active(app.doc)->id;
    stroke(); assert(arrlen(st_drawing(false)->items) == 1);
    tap(112,h-115); assert(ui.popup == ui_id("touch-delete-layer"));
    tap(137,h-172); assert(!ui.popup && doc_layer(app.doc, upper));
    tap(112,h-115); assert(ui.popup); back();
    assert(!ui.popup && doc_layer(app.doc, upper));
    tap(112,h-115); tap(280,h-172);
    assert(arrlen(app.doc->scene.layers) == 1 && !doc_layer(app.doc, upper));
    assert(doc_active(app.doc)->id == base_layer);
    tap(168,24);
    assert(arrlen(app.doc->scene.layers) == 2 && doc_active(app.doc)->id == upper);
    assert(arrlen(st_drawing(false)->items) == 1);
    // Undo the test stroke before continuing the drawing regression below.
    tap(168,24); assert(!st_drawing(false) || !arrlen(st_drawing(false)->items));
    stroke(); assert(arrlen(st_drawing(false)->items) == 1);
    tap(69,h-162); assert(app.tool == 'E');
    assert(contact_ring_radius() == 0); // selecting Eraser is not a drawing contact
    stroke(); assert(arrlen(st_drawing(false)->items) == 2 && st_drawing(false)->items[1].erase);
    tap(168,24); assert(arrlen(st_drawing(false)->items) == 1);
    tap(216,24); assert(arrlen(st_drawing(false)->items) == 2);

    tap(24,h-162); assert(app.tool == 'B');
    tap(24,h-162); assert(android_sheet_open());
    tap(60,h-490+44+88); assert(app.preset == 2);
    tap(w-24,h-490+22); assert(!android_sheet_open());
    tap(w-23,h-162); assert(android_sheet_open());
    PenSample p = {170,340,1,0,false};
    assert(!pen(PEN_DOWN, &p));  // not through the modal
    tap(47,h-35); assert(app.fill == app.swatches[8]);
    tap(w-24,h-438+22); assert(!android_sheet_open());
    tap(w-24,24); assert(android_sheet_open()); // library
    tap(42,160); assert(!android_sheet_open());
    tap(w-72,24); assert(android_sheet_open()); // properties
    tap(w-24,h-490+22); assert(!android_sheet_open());

    tap(72,24); assert(app.doc->path[0] && !app_tab_modified(app.tab));
    tap(120,24); assert(exports == 1);
    tap(24,24); assert(app.home);
    recent_preview(75,302);
    tap(65,305); assert(!app.home && arrlen(app.doc->scene.layers) == 2);
    assert(arrlen(st_drawing(false)->items) == 2);

    // Folder deletion keeps the nested artwork and preserves hierarchy on undo.
    app_commit();
    int child = doc_active(app.doc)->id;
    int folder = doc_add_layer(app.doc, LT_FOLDER, "Folder")->id;
    doc_move_layers(app.doc, &child, 1, folder, 1);
    doc_tl(app.doc)->active = folder;
    tick();
    assert(doc_layer(app.doc, child)->parent == folder);
    tap(112,h-115); tap(280,h-172);
    assert(!doc_layer(app.doc, folder) && doc_layer(app.doc, child)->parent == 0);
    tap(168,24); assert(doc_layer(app.doc, child)->parent == folder);
    tap(168,24); assert(!doc_layer(app.doc, folder) && arrlen(app.doc->scene.layers) == 2);

    w = 1280; h = 800; tick(); assert(stage_rect().w == 1232);
    tap(w-168,24); assert(app.settings);
    tap(840,125);  // Theme
    tap(640,227); assert(col_rgb(C_AC) == 0x7c8cff);
    tap(640,179); assert(col_rgb(C_AC) == 0xff5a36);
    tap(344,79); assert(!app.settings);
    tap(w-72,24); assert(android_sheet_open()); // tablet: color before Library
    tap(w-24,22); assert(!android_sheet_open());
    w = 320; h = 280; tick();
    tap(296,211); assert(android_sheet_open()); // phone: dock bottom
    tap(185,80); assert(app.color_target == 1);
    float old_hue = app.hue;
    tap(160,110); assert(app.hue != old_hue);
    tap(160,145); assert(app.sat > .4f && app.sat < .6f && app.val > .4f && app.val < .6f);
    tap(150,207); assert(app.alpha > .3f && app.alpha < .6f);
    tap(285,245); tap(34,246); assert(app.stroke == app.swatches[7]);
    tap(296,22); assert(!android_sheet_open());

    tap(220,24); assert(app.settings); // compact phone Settings gear
    assert(!pen(PEN_DOWN, &p));
    assert(!app.smart_shape);
    tap(240,173); assert(app.smart_shape); // Smart Shape at the top even in split-screen
    swipe(240,175,87,false); // Smart Shape control -> Auto-save; don't toggle
    assert(app.smart_shape && app.autosave_min == 0);
    tap(103,173); assert(app.autosave_min == 1);
    swipe(130,173,85,true); // same gesture, entire drag in one frame
    assert(app.autosave_min == 1 && app.recovery_min == 2);
    tap(132,173); assert(app.recovery_min == 1);
    for (int i = 0; i < 6; i++) swipe(235,240,135,false); // clamp to last row
    bool scrub = app.scrub_audio;
    tap(scrub ? 90 : 230,230); assert(app.scrub_audio != scrub);
    for (int i = 0; i < 6; i++) swipe(235,135,240,false); // back to first row
    tap(80,173); assert(!app.smart_shape);
    tap(240,173); assert(app.smart_shape);
    tap(160,84);   // Performance tab
    tap(240,173); assert(app.gpu_low);
    back(); assert(!app.settings && !app.home);
    app.autosave_min = app.recovery_min = 0; app.gpu_low = app.smart_shape = false;
    settings_load();
    assert(app.autosave_min == 1 && app.recovery_min == 1 && app.gpu_low && app.smart_shape);
    tap(220,24); assert(app.settings);
    tap(160,84); tap(85,173); assert(!app.gpu_low);
    tap(34,36); assert(!app.settings); // back button at smallest screen
    exercise_custom_theme();

    w = 320; h = 600; tick(); smart_shape_contact();
    smart_shape_drag_contact();
    stroke();
    tap(22,24); assert(app_modal());
    tap(160,338); assert(!app_modal() && !app.home);  // Cancel
    tap(22,24); tap(253,338); assert(app.home);       // Save and close
    recent_preview(61,294);
    exercise_scroll_lists();
}

int main(int argc, char **argv) {
    assert(argc == 2);
    storage = argv[1];
    EGLDisplay egl = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(egl != EGL_NO_DISPLAY && eglInitialize(egl, NULL, NULL));
    assert(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint wanted[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
                             EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    EGLConfig cfg; EGLint n;
    assert(eglChooseConfig(egl, wanted, &cfg, 1, &n) && n > 0);
    EGLSurface surface = eglCreatePbufferSurface(egl, cfg, (EGLint[]){EGL_WIDTH,1280,EGL_HEIGHT,800,EGL_NONE});
    EGLContext ctx = eglCreateContext(egl, cfg, EGL_NO_CONTEXT, (EGLint[]){EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE});
    assert(surface != EGL_NO_SURFACE && ctx != EGL_NO_CONTEXT && eglMakeCurrent(egl,surface,surface,ctx));
    sg_environment env = {.defaults={.sample_count=1, .color_format=SG_PIXELFORMAT_RGBA8, .depth_format=SG_PIXELFORMAT_NONE}};
    sg_setup(&(sg_desc){.environment=env,.logger.func=slog_func});
    stm_setup(); font_init(1); gfx_init(env);
    exercise();
    font_shutdown(); gfx_shutdown(); sg_shutdown();
    eglDestroyContext(egl,ctx); eglDestroySurface(egl,surface); eglTerminate(egl);
    puts("PASS: native Home, touch editor, scrollable settings/timeline/brushes/library, timed Smart Shape preview/Undo, contact-only cursor, HSVA, layer delete/reparent, history and VXA reopen");
}
