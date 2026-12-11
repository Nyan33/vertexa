// Drives the production renderer on a real GLES 3 pbuffer. No Java drawing,
// desktop mocks or window manager required.
#include <EGL/egl.h>
#include <GLES3/gl3.h>

#define SOKOL_GFX_IMPL
#include "sokol/sokol_gfx.h"
#undef SOKOL_GFX_IMPL
#define SOKOL_TIME_IMPL
#include "sokol/sokol_time.h"
#undef SOKOL_TIME_IMPL
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#define STB_RECT_PACK_IMPLEMENTATION
#include "stb/stb_rect_pack.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

#include "app/app.h"
#include "platform/platform.h"
#include "brush/brush.h"
#include "render/scene.h"
#include "gfx/font.h"
#include "../src/app/stage.c"
#include <stdarg.h>

enum { W = 160, H = 112 };
// The production Stage handler and renderer are under test. Other interactive
// tools aren't active; give them their no-selection/no-popup behavior.
App app;
Ui ui;
Color THEME[TC_COUNT];
bool app_modal(void) { return false; }
bool app_tool_paints(char t) { return t == 'E' || t == 'B' || t == 'Y'; }
void app_play(bool on) { app.playing = on; }
void app_commit(void) { hist_commit(app.doc); }
int texture_bitmap(const char *name) { (void)name; return 0; }
int tipimg_bitmap(const char *name) { (void)name; return 0; }
UiId ui_id(const char *s) { (void)s; return 1; }
void plat_pen_handler(PenHandler handler) { (void)handler; }
bool plat_pen_logging(void) { return false; }
void plat_pen_log(const char *fmt, ...) { (void)fmt; }
bool shape_preview(Item **result, int *n) { (void)result; (void)n; return false; }
u32 select_signature(void) { return 0; }
void select_render(DrawList *dl, Mat m) { (void)dl; (void)m; }
bool text_editing(void) { return false; }
Drawing *text_stage_preview(const Layer **layer, int *frame) { (void)layer; (void)frame; return NULL; }

static unsigned errors;

static void check(bool valid, const char *why) {
    if (!valid) { fprintf(stderr, "FAIL: %s\n", why); exit(EXIT_FAILURE); }
}

void vx_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
    fputc('\n', stderr);
}

static void sg_log(const char *tag, uint32_t level, uint32_t id,
                   const char *message, uint32_t line, const char *file, void *user) {
    (void)tag; (void)file; (void)line; (void)user;
    if (level <= 1) errors++;
    fprintf(stderr, "Sokol[%u/%u] %s\n", level, id, message ? message : "?");
}

static void pixel(int x, int y, bool window, const u8 rgb[3], int tol, const char *why) {
    u8 p[4] = {0};
    glReadPixels(x, window ? H - 1 - y : y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    for (int i = 0; i < 3; i++) {
        if (abs(p[i] - rgb[i]) <= tol) continue;
        fprintf(stderr, "(%d,%d) actual rgba %u %u %u %u, expected rgb %u %u %u\n", x, y,
                p[0], p[1], p[2], p[3], rgb[0], rgb[1], rgb[2]);
        check(false, why);
    }
}
#define PIX(x,y,window,r,g,b,tol,why) pixel(x,y,window,(u8[]){r,g,b},tol,why)

static Drawing *draw(Doc *doc, Layer *layer) {
    Key *key = doc_key_at(layer, 1);
    check(key != NULL, "layer without frame one");
    key->d = doc_new_drawing(doc);
    return &doc->drawings[key->d];
}

static Item box(float x, float y, float w, float h, Color c) {
    Item it = {.kind=IT_FILL, .color=c, .m=mat_id(), .alpha=1};
    arrput(it.poly, v2(x,y)); arrput(it.poly,v2(x+w,y)); arrput(it.poly,v2(x+w,y+h)); arrput(it.poly,v2(x,y+h));
    arrput(it.starts, 0);
    item_bounds(&it);
    return it;
}

static Doc *test_doc(void) {
    Doc *d = doc_new();
    Layer *a = doc_active(d);
    Drawing *da = draw(d, a);
    arrput(da->items, box(0,0,W,48,hex(0xb02030)));
    arrput(da->items, box(0,48,W,H-48,hex(0x3040b0)));

    Layer *b = doc_add_layer(d, LT_VECTOR, "Erase only this layer");
    Drawing *db = draw(d, b);
    arrput(db->items, box(12,10,106,65,hex(0x30a060)));
    Builder bb = {0};
    bb_begin(&bb, (BrushOpts){.size = 20, .aspect = 1, .tip = TIP_ROUND, .color = 0xffffffff, .erase = 1, .unit = 1});
    bb_add(&bb, 20, 32, 1, 0);
    bb_add(&bb, 89, 32, 1, 0);
    Stroke erase = bb_finish(&bb);
    arrput(db->items, erase);
    bb_free(&bb);

    Layer *c = doc_add_layer(d, LT_VECTOR, "Gradient and non-zero/even-odd coverage");
    Drawing *dc = draw(d, c);
    Item fill = box(122,8,36,64,0xffffffff);
    fill.grad = GR_LINEAR;
    fill.m = mat_mul(mat_tr(140,0), mat_scale(36.0f/1638.4f,1));
    arrput(fill.stops, ((GStop){0,hex(0x0010ff)}));
    arrput(fill.stops, ((GStop){1,hex(0xff1000)}));
    arrput(fill.starts, 4);
    arrput(fill.poly, v2(136,23)); arrput(fill.poly, v2(144,23)); arrput(fill.poly, v2(144,47)); arrput(fill.poly, v2(136,47));
    arrput(dc->items, fill);

    Layer *mix = doc_add_layer(d, LT_VECTOR, "Nonseparable backend pass");
    mix->blend = BLEND_DIFFERENCE;
    Drawing *dm = draw(d, mix);
    arrput(dm->items, box(32,84,24,16,hex(0x604020)));
    return d;
}

static void run_frame(const sg_environment *env, const sg_swapchain *window, int samples) {
    Frame frame = {0}; Target target = {0}; Pool pool = {0};
    target_make(&target, W, H, samples);
    PipeSet stage = gfx_make_pipes(samples, SG_PIXELFORMAT_RGBA8, SG_PIXELFORMAT_DEPTH_STENCIL);
    frame_begin(&frame, &target, &pool, font_view());
    Doc *doc = test_doc();
    render_timeline(&frame, doc, &doc->scene, 1, mat_id(), 1, 0, 0, false);

    // Check an effect that samples outside the texture; the horizontal
    // shadow/blur direction must follow the same coords in all passes.
    check(frame_push(&frame), "filter group");
    dl_rect(frame_dl(&frame), rect(0,85,11,15), hex(0xffffff));
    Filter blur = {.type=FX_BLUR,.quality=1,.bx=15,.by=1};
    frame_filter(&frame, &blur, 1, rect(0,77,24,30));
    frame_pop(&frame, BLEND_NORMAL, 1);

    // Same offscreen texture is displayed through a simulated Android surface.
    DrawList ui = {0};
    dl_reset(&ui, 1, rect(0,0,W,H));
    dl_set_tex(&ui, font_view());
    dl_image(&ui, rect(0,0,W,H), target.v_tex.id, 0xffffffff, 0,0,1,1);
    dl_push_clip(&ui, rect(12,80,10,8));
    dl_rect(&ui, rect(8,76,20,16), hex(0xffee00));
    dl_pop_clip(&ui);
    font_draw(&ui, F_H2, 72, 101, "НO", hex(0xffffff));
    icon_draw(&ui, IC_BRUSH, v2(106,94), ICON_M, false, hex(0xffffff));

    DrawList *lists[512];
    int n = frame_lists(&frame, lists, 511);
    check(n < 511, "list overflow");
    lists[n++] = &ui;
    gfx_upload(lists, n);
    frame_passes(&frame, &stage, (float[]){0,0,0,0});
    // The Home thumbnail reads the first frame directly from the resolved
    // stage texture, not the presented framebuffer (different y axis).
    u8 thumb[H][W][4];
    check(!plat_read_image(target.res, W-1, H, &thumb[0][0][0]), "mismatched thumbnail extents");
    glPixelStorei(GL_PACK_ROW_LENGTH, W+10);
    check(plat_read_image(target.res, W, H, &thumb[0][0][0]), "thumbnail readback");
    GLint row_length;
    glGetIntegerv(GL_PACK_ROW_LENGTH, &row_length);
    check(row_length == W+10, "thumbnail altered pixel packing");
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    check(thumb[5][5][0] == 176 && thumb[5][5][3] == 255 && thumb[73][5][2] == 176,
          "thumbnail color or row orientation");
    sg_begin_pass(&(sg_pass){.swapchain=*window});
    gfx_draw(&ui, gfx_swapchain_pipes(), W, H);
    sg_end_pass();
    sg_commit();

    check(sg_query_backend() == SG_BACKEND_GLES3 && errors == 0, "Sokol GLES validation");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    PIX(5,5,true, 176,32,48,1,"offscreen image top not presented on top");
    PIX(5,73,true,48,64,176,1,"offscreen image bottom not presented on bottom");
    PIX(40,28,true,176,32,48,1,"eraser didn't reveal the lower layer");
    PIX(40,20,true,48,160,96,1,"eraser removed pixels outside its stencil");
    PIX(126,18,true,31,16,224,5,"gradient ramp orientation");
    PIX(140,35,true,176,32,48,1,"gradient stencil didn't reserve the hole");
    PIX(153,18,true,223,16,32,5,"gradient ramp interpolation");
    PIX(40,93,true,48,0,144,1,"composite pass sampled wrong texels");
    PIX(16,84,true,255,238,0,1,"surface scissor failed at the lower side");
    PIX(16,76,true,48,64,176,1,"surface scissor covered pixels above the cut");
    u8 p[4];
    glReadPixels(0, H-1-93, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    check(p[0] > 115 && p[0] < 183, "filter didn't blur against transparent borders");
    int light = 0;
    for (int y=83; y<103; y++) for (int x=72; x<116; x++) {
        glReadPixels(x,H-1-y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,p);
        if(p[0]>160 && p[1]>160 && p[2]>180) light++;
    }
    check(light>45, "font atlas or Phosphor glyphs not rendered");
    check(glGetError()==GL_NO_ERROR, "GL error after readback");
    sg_reset_state_cache();

    doc_free(doc); target_free(&target); pool_free(&pool); gfx_free_pipes(&stage);
    (void)env;
}

static void present_stage(const sg_swapchain *window) {
    DrawList *lists[512], dl = {0};
    scene_frame_start();
    int n = stage_lists(lists, 511);
    check(n < 511, "stage pass list overflow");
    dl_reset(&dl, 1, rect(0,0,W,H));
    dl_image(&dl, rect(0,0,W,H), S.tgt.v_tex.id, 0xffffffff,0,0,1,1);
    lists[n++] = &dl;
    gfx_upload(lists, n);
    stage_render();
    sg_begin_pass(&(sg_pass){.swapchain=*window});
    gfx_draw(&dl, gfx_swapchain_pipes(), W, H);
    sg_end_pass();
    sg_commit();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    sg_reset_state_cache();
    check(errors == 0 && glGetError()==GL_NO_ERROR, "rendered Stage without errors");
    arrfree(dl.v); arrfree(dl.idx); arrfree(dl.cmd); arrfree(dl.clips); arrfree(dl.ub);
}

static void live_erase_test(const sg_swapchain *window) {
    History history = {0}; hist_bind(&history);
    app.doc = doc_new();
    app.doc->w = W; app.doc->h = H;
    app.tool = 'B'; app.eraser_size = 24;
    Drawing *dr = draw(app.doc, doc_active(app.doc));
    arrput(dr->items, box(0,0,W,H,hex(0x3040b0)));
    Layer *top = doc_add_layer(app.doc, LT_RASTER, "Artwork to erase");
    app.doc->scene.active = top->id;
    dr = draw(app.doc, top);
    arrput(dr->items, box(18,19,56,41,hex(0x30a060)));
    u8 *pixels = malloc(4*4*4);
    for (int i=0; i<16; i++) memcpy(pixels + i*4, (u8[]){228,113,47,255}, 4);
    int bitmap_id = bitmap_add_pixels("paint chip", 4, 4, pixels, false);
    check(bitmap_id != 0, "bitmap fixture");
    doc_add_bitmap(app.doc, bitmap_id);
    arrput(dr->items, ((Item){.kind=IT_BITMAP,.sym=bitmap_id,.alpha=1,
          .m=mat_mul(mat_tr(74,19),mat_scale(10,10))}));

    stage_init();
    S.r = rect(0,0,W,H); S.z = S.px = 1;
    ensure_targets(W,H);
    present_stage(window);
    PIX(50,34,true,48,160,96,1,"original vector artwork");
    PIX(96,34,true,228,113,47,1,"original bitmap artwork");
    const u32 version = app.doc->version;
    PenSample p = {.x=30,.y=34,.pressure=0.4f,.eraser=true};
    check(pen_input(PEN_DOWN, &p), "eraser tip claim");
    for (; p.x < 116; p.x += 3) check(pen_input(PEN_MOVE, &p), "eraser tip move");
    present_stage(window);
    PIX(50,34,true,48,64,176,1,"live vector erase did not reveal the lower layer");
    PIX(96,34,true,48,64,176,1,"live bitmap erase did not reveal the lower layer");
    PIX(96,55,true,228,113,47,1,"live erase removed uncontacted bitmap pixels");
    check(arrlen(dr->items) == 2 && app.doc->version == version && arrlen(history.undo) == 0, "live erase mutated document or history");
    stage_pen_discard();
    check(!stage_pen_active() && !ui.active, "cancel didn't release the Stage");
    present_stage(window);
    PIX(50,34,true,48,160,96,1,"cancel didn't restore vector");
    PIX(96,34,true,228,113,47,1,"cancel didn't restore bitmap");
    check(arrlen(dr->items) == 2 && arrlen(history.undo) == 0, "cancel left an erasure in history");

    p.x = 30;
    check(pen_input(PEN_DOWN, &p), "second eraser contact");
    for (; p.x < 116; p.x += 3) check(pen_input(PEN_MOVE, &p), "second eraser movement");
    check(pen_input(PEN_UP, NULL), "second eraser contact release");
    check(arrlen(dr->items) == 3 && dr->items[2].erase && arrlen(history.undo) == 1, "release didn't commit a single erase stroke");
    present_stage(window);
    PIX(96,34,true,48,64,176,1,"committed erase doesn't match live preview");
    app.doc = hist_undo(app.doc);
    check(app.doc && arrlen(history.undo) == 0, "erase needed more than one Undo");
    present_stage(window);
    PIX(96,34,true,228,113,47,1,"Undo didn't restore bitmap");
    PIX(50,34,true,48,160,96,1,"Undo didn't restore vector");
    hist_clear(); hist_bind(NULL);
    doc_free(app.doc); app.doc = NULL;
}

int main(void) {
    EGLDisplay egl = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    check(egl != EGL_NO_DISPLAY && eglInitialize(egl, NULL, NULL), "EGL display (run with EGL_PLATFORM=surfaceless)");
    check(eglBindAPI(EGL_OPENGL_ES_API), "EGL GLES API");
    const EGLint wanted[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
                             EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,
                             EGL_DEPTH_SIZE,0,EGL_STENCIL_SIZE,0,EGL_SAMPLES,0,EGL_NONE};
    EGLConfig cfg; EGLint n;
    check(eglChooseConfig(egl, wanted, &cfg, 1, &n) && n > 0, "GLES config");
    EGLSurface surface = eglCreatePbufferSurface(egl, cfg, (EGLint[]){EGL_WIDTH,W,EGL_HEIGHT,H,EGL_NONE});
    EGLContext ctx = eglCreateContext(egl, cfg, EGL_NO_CONTEXT, (EGLint[]){EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE});
    check(surface != EGL_NO_SURFACE && ctx != EGL_NO_CONTEXT && eglMakeCurrent(egl,surface,surface,ctx), "GLES pbuffer");
    fprintf(stderr, "Renderer: %s (%s)\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

    const sg_environment env = {.defaults = {.color_format=SG_PIXELFORMAT_RGBA8,.depth_format=SG_PIXELFORMAT_NONE,.sample_count=1}};
    const sg_swapchain wind = {.width=W,.height=H,.sample_count=1,.color_format=SG_PIXELFORMAT_RGBA8,.depth_format=SG_PIXELFORMAT_NONE};
    stm_setup();
    sg_setup(&(sg_desc){.environment=env,.logger.func=sg_log});
    gfx_init(env);
    font_init(1);
    run_frame(&env, &wind, 1);
    int msaa = gfx_target_samples(8);
    if (msaa > 1) run_frame(&env, &wind, msaa);
    live_erase_test(&wind);

    font_shutdown(); gfx_shutdown(); sg_shutdown();
    eglDestroyContext(egl,ctx); eglDestroySurface(egl,surface); eglTerminate(egl);
    printf("PASS: real GLES3 scene, clip origin, gradient hole, layered erase, blend, filter edge, font/icon and Stage live bitmap+vector erase/cancel/Undo (MSAA %dx)\n", msaa);
    return 0;
}
