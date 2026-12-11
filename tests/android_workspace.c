// Host GLES integration test. Route UI presses and registered pen samples to
// app_frame, and submit every frame (including transitions) through Sokol.
// This does not emulate Android MotionEvent, SAF, native audio or lifecycle.
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <assert.h>
#include <stdarg.h>
#include <sys/stat.h>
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

static void exercise(void) {
    app_init(); stage_init(); app_close_tab(0); tick();
    assert(app.home);
    tap(100,185); tap(190,389);  // Custom
    assert(ui.popup == ui_id("size-pad"));
    tap(65,345); tap(175,345); tap(275,345); tap(275,495); // 123, Done
    tap(95,125); assert(!app.home && app.doc->w == 123);
    tap(24,24); assert(app.home);
    tap(100,185); tap(100,255);  // FNF character
    tap(266,125); assert(opens == 1);
    tap(95,125); assert(!app.home && app.doc->w == 1280);
    stroke(); assert(arrlen(st_drawing(false)->items) == 1);
    tap(69,h-115); assert(arrlen(app.doc->scene.layers) == 2);
    stroke(); assert(arrlen(st_drawing(false)->items) == 1);
    tap(69,h-162); assert(app.tool == 'E');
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

    w = 1280; h = 800; tick(); assert(stage_rect().w == 1232);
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

    w = 320; h = 600; tick(); stroke();
    tap(22,24); assert(app_modal());
    tap(160,338); assert(!app_modal() && !app.home);  // Cancel
    tap(22,24); tap(253,338); assert(app.home);       // Save and close
    recent_preview(61,294);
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
    puts("PASS: native Home, touch editor, HSVA, layers, history, VXA save, thumbnails and reopen");
}
