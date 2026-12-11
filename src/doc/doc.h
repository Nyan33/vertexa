// Document model: timelines (scene + symbols), layers, keyframes, drawings and their items.
#pragma once
#include "base.h"

enum { LT_VECTOR, LT_RASTER, LT_CAMERA, LT_AUDIO, LT_FOLDER, LT_MASK, LT_GUIDE, LT_REFERENCE, LT_COUNT };
enum { TW_NONE, TW_CLASSIC, TW_SHAPE };
enum { TIP_ROUND, TIP_OVAL, TIP_SQUARE };
// Animate's blend modes, in its order. Alpha and Erase work inside a group with Layer blending.
enum { BLEND_NORMAL, BLEND_LAYER, BLEND_DARKEN, BLEND_MULTIPLY, BLEND_LIGHTEN, BLEND_SCREEN, BLEND_OVERLAY, BLEND_HARDLIGHT,
       BLEND_ADD, BLEND_SUBTRACT, BLEND_DIFFERENCE, BLEND_INVERT, BLEND_ALPHA, BLEND_ERASE, BLEND_COUNT };
extern const char *BLEND_NAMES[BLEND_COUNT];
enum { IT_STROKE, IT_FILL, IT_INSTANCE, IT_BITMAP, IT_TEXT };
enum { TEXT_INTER, TEXT_INTER_SEMIBOLD, TEXT_MONO, TEXT_FONT_COUNT };
#define TEXT_CAP 512 /* UTF-8 bytes, including NUL */
enum { ITF_LINEAR = 1, ITF_CLOSED = 2 };          // stroke flags: straight segments (shapes), closed outline
enum { SYM_GRAPHIC, SYM_MOVIECLIP };
enum { LOOP_LOOP, LOOP_ONCE, LOOP_SINGLE };

extern const char *LAYER_TYPE_NAMES[LT_COUNT];

typedef struct { float x, y, r; } SPt;

// Animate's filters on a symbol instance, applied in order. Blur sizes are box widths in pixels,
// quality 1..3 is how many times the box runs; strength 1 = 100 %.
enum { FX_BLUR, FX_GLOW, FX_SHADOW, FX_ADJUST, FX_COUNT };
enum { FXF_INNER = 1, FXF_KNOCKOUT = 2, FXF_HIDE = 4, FXF_OFF = 8 };
typedef struct {
    u8 type, quality, flags, pad;
    float bx, by, strength, angle, dist;   // angle in degrees
    Color color;
    float adj[4];                          // adjust colour: brightness, contrast, saturation (-100..100), hue (-180..180)
} Filter;
extern const char *FILTER_NAMES[FX_COUNT];

// colour effect (Animate's Color in Properties): c' = c * mul + add, 0..1 units; kind tells the panel what it is
enum { CX_NONE, CX_BRIGHTNESS, CX_TINT, CX_ADVANCED };
typedef struct { u8 kind; float amount; Color tint; float mul[4], add[4]; } ColorFx;
void colorfx_update(ColorFx *c);   // mul / add from kind, amount and tint (brightness, tint)

// gradient fills: stops by position 0..1; m maps gradient space (-819.2..819.2 across) into the drawing
enum { GR_NONE, GR_LINEAR, GR_RADIAL };
enum { SP_PAD, SP_REFLECT, SP_REPEAT };
typedef struct { float pos; Color c; } GStop;

// One thing in a drawing, in paint order:
//  - stroke: centerline nodes with radius, drawn as the area its tip sweeps
//  - fill: closed contours (even-odd), e.g. from the paint bucket or shape tools
//  - instance: a placed symbol
//  - bitmap: a placed image (sym = bitmap id, m maps its pixels into the drawing)
typedef struct {
    u8 kind, erase, tip, texture, flags, loop;
    u8 blend;                // instance / bitmap blend mode
    Color color;
    float angle, aspect;     // stroke tip
    SPt *pts;                // stroke centerline (stb_ds)
    V2 *poly;                // fill contours, concatenated (stb_ds)
    int *starts;             // fill contour start indices (stb_ds)
    int sym, first;          // instance: symbol id, first frame; bitmap: bitmap id; fill: a bitmap to fill with;
                             // stroke with texture set: the texture's bitmap (alpha = grain density, m = its scale)
    Mat m;                   // instance / bitmap placement; fill: bitmap or gradient matrix
    float alpha;             // instance color effect
    ColorFx cx;              // instance colour effect (brightness, tint, advanced)
    Filter *filters;         // instance filters (stb_ds)
    u8 grad, spread;         // fill: gradient kind, spread
    GStop *stops;            // fill: gradient stops (stb_ds)
    int img;                 // stroke drawn with an image instead of the vector tip (a bitmap id, 0: none)
    float img_gap;           // IMG_STAMPS: distance between the stamps, drawing units
    float img_r0, img_r1, img_w0, img_w1;   // width across the image: w0 where the radius is r0 (no pressure),
                                            // w1 where it is r1 (full pressure), in between by the radius
    u8 img_mode, img_flags;  // IMG_*, IMGF_*
    int dual_img;            // a second image whose stamps mask the stroke (Clip Studio's dual brush), 0: none
    float dual_gap, dual_angle, dual_scale;   // its spacing (drawing units), angle (radians), size against the stroke's
    u8 dual_flags;           // IMGF_*
    char *text;             // editable UTF-8 for IT_TEXT; generated vector contours live in poly/starts
    float text_size;
    u8 text_font;
    float bx0, by0, bx1, by1;   // bounds in drawing space (strokes and fills)
} Item;

// The renderer and the Properties preview use the same gradient interpolation.
Color gradient_sample(const GStop *stops, int count, float pos);
void fill_set_gradient(Item *it, u8 kind, Color second);
int gradient_add_stop(Item *it);
bool gradient_remove_stop(Item *it, int index);
bool gradient_move_stop(Item *it, int index, float pos);

enum { IMG_NONE, IMG_STAMPS, IMG_ALONG };   // the image stamped along the stroke / stretched over all of it
enum { IMGF_FLIP_X = 1, IMGF_FLIP_Y = 2, IMGF_FIXED = 4 };   // FIXED: stamps don't turn with the stroke
typedef Item Stroke;   // brush code still speaks about strokes

typedef struct { Item *items; bool used; } Drawing;

// d: drawing index, -1 = blank. cam (camera layers): centre x, y, zoom, rotation; zoom 0 = the whole stage
// Ease of a tween (on its first key): Animate's classic ease (amount -100 in .. 100 out), its preset families
// with in / out / in-out, or a custom curve: cubic Bezier segments a0 c c a1 c c a2 ... from (0,0) to (1,1)
enum { EASE_NONE, EASE_CLASSIC, EASE_QUAD, EASE_CUBIC, EASE_QUART, EASE_QUINT, EASE_SINE, EASE_BACK, EASE_CIRC,
       EASE_BOUNCE, EASE_ELASTIC, EASE_CUSTOM, EASE_COUNT };
enum { EASE_IN, EASE_OUT, EASE_INOUT };
extern const char *EASE_NAMES[EASE_COUNT];
#define EASE_PTS 13   // up to four segments
typedef struct { int f; int d; u8 tw; char label[32]; float cam[4];
                 u8 ease, ease_dir, nez; float ease_amt; V2 ez[EASE_PTS]; } Key;
Mat doc_tween_matrix(Mat a, Mat b, float t);
float key_ease(const Key *k, float t);   // eased 0..1 for the tween that starts at k
void key_ease_custom_default(Key *k);
bool ease_from_name(const char *method, u8 *ease, u8 *dir);   // XFL method names (quadIn, backOut, ...)

typedef struct {
    int id;
    char name[48];
    u8 type;
    Color color;          // label color
    int parent;           // folder id or 0
    Key *keys;            // sorted by f
    int len;              // last frame with content
    bool hidden, locked, collapsed;
    bool transparent;     // seen through (Animate's Shift-click on the eye)
    u8 see_pct;           // how much: Animate's alphaPercent (0 = the default, 50)
    float opacity;        // 0..1
    u8 blend;
    int sound;            // audio layers: sound id in the session's sound bank (0 = none)
    int sound_frame;      // the frame the sound starts on
    int rig_bone;         // scene layer: 1-based bone, 0 inherits from its group
} Layer;

typedef struct { Layer *layers; int len, active, frame; } Timeline;
typedef struct { int id; char name[64]; u8 type; Timeline tl; } Symbol;

typedef struct { bool on; int r0, r1, f0, f1; } Sel;  // r = visible row index

// Export Symbols settings, kept with the document. A clip is one animation: a symbol ("sym:<id>") or,
// without symbols, a frame label range of the scene ("label:<name>").
enum { XF_SPARROW, XF_VSLICE, XF_PSYCH };
typedef struct { char key[64]; char anim[48]; char prefix[64]; int fps; bool loop; float off[2]; } ExportClip;
typedef struct { int format; char id[48]; float scale, pos[2]; ExportClip *clips; } ExportSettings;

enum { RIG_MAX_BONES = 96, RIG_MAX_KEYS = 100000 };
typedef struct { int frame; float angle; V2 offset; } RigKey;
typedef struct { int frame; V2 position; bool enabled, flip; } RigTargetKey;
typedef struct { char name[48]; int parent; V2 origin; float angle, length; RigKey *keys; RigTargetKey *targets; } RigBone;
typedef struct { Mat rest, posed, delta; } RigMatrix;
typedef struct { int upper, lower; RigKey a, b; V2 joint; Mat space; float rest_a, rest_b, length, bend; } RigIK;
enum { WARP_SIDE = 3, WARP_POINTS = 9, WARP_MAX_LAYERS = 128, WARP_MAX_KEYS = 4096 };
typedef struct { int frame; V2 offset[WARP_POINTS]; } WarpKey;
typedef struct { int driver; float angle; V2 offset[WARP_POINTS]; } WarpCorrective;
typedef struct { int layer; Rect box; WarpKey *keys; WarpCorrective corrective; } Warp;

typedef struct Doc {
    char name[64];
    char path[512];
    int w, h, fps;
    bool loop_on; int loop_a, loop_b;
    bool onion_on; int onion_prev, onion_next;
    Timeline scene;
    RigBone *bones;
    Warp *warps;
    Symbol *symbols;
    int edit[8], nedit;   // symbols being edited in place (empty = the scene)
    Mat edit_m[8];        // where each edited symbol sits in its parent's space
    Drawing *drawings;
    int *bitmaps;         // the bitmaps in this document's library (ids in the bitmap bank)
    int next_id;
    Sel sel;
    ExportSettings xp;
    Color bg;             // background colour (the stage paper)
    u32 version;          // bumped on every content change
} Doc;

bool rig_ik_init(const Doc *d, int bone, int frame, RigIK *ik);
bool rig_ik_solve(const RigIK *ik, V2 target, bool flip, RigKey *a, RigKey *b);
bool rig_adjust_rest(Doc *d, int bone, V2 at, bool tip);
bool rig_can_reparent(const Doc *d, int bone, int parent);
int rig_reparent(Doc *d, int bone, int parent); // remaps scene binding IDs; returns new selection

Warp *warp_find(const Doc *d, int layer);
Warp *warp_add(Doc *d, int layer, Rect box);
bool warp_delete(Doc *d, int layer);
bool warp_has_key(const Warp *w, int frame);
bool warp_put_key(Doc *d, Warp *w, WarpKey k);
bool warp_delete_key(Doc *d, Warp *w, int frame);
WarpKey warp_at(const Warp *w, int frame);
float rig_pose_angle(const Doc *d, int bone, const RigMatrix *pose);
float warp_corrective_weight(const Doc *d, const Warp *w, const RigMatrix *pose);
WarpKey warp_evaluate(const Doc *d, const Warp *w, int frame, const RigMatrix *pose);
bool warp_set_corrective(Doc *d, Warp *w, WarpCorrective c);
V2 warp_node(const Warp *w, int i);
V2 warp_point(const Warp *w, const WarpKey *k, V2 p);
float warp_max_offset(const WarpKey *k);

Doc *doc_new(void);
void doc_free(Doc *d);
Doc *doc_clone(const Doc *d);
Doc *rig_demo_doc(void);
int rig_add_bone(Doc *d, int parent, V2 origin, V2 tip);
bool rig_delete_bone(Doc *d, int bone);
RigKey rig_key_at(const RigBone *b, int frame);
bool rig_has_key(const RigBone *b, int frame);
bool rig_put_key(Doc *d, int bone, RigKey k);
bool rig_remove_key(Doc *d, int bone, int frame);
bool rig_target_can_bind(const Doc *d, int lower);
bool rig_target_put(Doc *d, int lower, RigTargetKey k);
// End the pin without rewriting its approach. Optionally bake the evaluated arm on release.
bool rig_target_release(Doc *d, int lower, int frame, bool match_pose);
bool rig_target_remove(Doc *d, int lower, int frame);
bool rig_target_has_key(const RigBone *b, int frame);
RigTargetKey rig_target_at(const RigBone *b, int frame);
void rig_evaluate(const Doc *d, int frame, RigMatrix *out);
int rig_layer_bone(Timeline *t, const Layer *l, int count);
void doc_touch(Doc *d);
bool doc_set_timing(Doc *d, int len, int loop_a, int loop_b, bool snapshot);

// the timeline being edited (scene or the innermost symbol being edited)
Timeline *doc_tl(Doc *d);
Symbol *doc_symbol(Doc *d, int id);
Timeline *doc_symbol_tl(Doc *d, int id);
int doc_editing(Doc *d);                       // symbol id being edited, 0 = scene
void doc_enter_symbol(Doc *d, int id, Mat m);
Mat doc_edit_matrix(Doc *d);                   // editing space -> scene space
void doc_exit_symbol(Doc *d);                 // one level up
int doc_symbol_len(Doc *d, int id);
int symbol_frame(Doc *d, const Item *inst, int off);
const char *doc_symbol_frame_label(Doc *d, int id, int frame);
// Set one graphic instance. Auto Key splits an ordinary held exposure, not a tween.
bool doc_can_pick_symbol_frame(Doc *d, Layer *l, int frame, int item, bool auto_key);
bool doc_pick_symbol_frame(Doc *d, Layer *l, int frame, int item, int variant, bool auto_key);

Layer *doc_layer(Doc *d, int id);
int doc_layer_index(Doc *d, int id);
Layer *doc_active(Doc *d);
Layer *doc_parent(Doc *d, const Layer *l);
int doc_depth(Doc *d, const Layer *l);
bool doc_hidden(Doc *d, const Layer *l);
bool doc_locked(Doc *d, const Layer *l);
bool doc_drawable(const Layer *l);
int doc_rows(Doc *d, int *out, int cap);       // indices of visible (not collapsed away) layers
int doc_targets(Doc *d, Layer **out, int cap); // layers an edit applies to (selection or active), folders expanded

Key *doc_key_for(Layer *l, int f);             // keyframe whose span covers f
Key *doc_key_at(Layer *l, int f);
int doc_key_index_for(Layer *l, int f);
int doc_span_end(Layer *l, int ki);
int doc_content_end(Doc *d);

int doc_new_drawing(Doc *d);
int doc_clone_drawing(Doc *d, int src);
Drawing *doc_drawing_for_edit(Doc *d, Layer *l, int f);
Drawing *doc_drawing_at(Doc *d, Layer *l, int f);   // NULL when blank / empty frame
void item_free(Item *it);
Item item_copy(const Item *it);
void item_bounds(Item *it);
void stroke_free(Stroke *s);
void stroke_bounds(Stroke *s);

Layer *doc_add_layer(Doc *d, u8 type, const char *name);   // above the active layer (inside its folder)
void doc_delete_layer(Doc *d, int id);
bool doc_delete_symbol(Doc *d, int id);   // false: still used somewhere
void doc_move_frames(Doc *d, Layer **ls, int n, int f0, int f1, int df);
bool doc_move_layers(Doc *d, const int *ids, int n, int ref, int where);   // where: 0 above, 1 into (folder), 2 below
int doc_add_symbol(Doc *d, const char *name, u8 type);     // empty symbol with one layer

void doc_insert_frames(Doc *d, Layer **ls, int n, int f, int count);
void doc_remove_frames(Doc *d, Layer **ls, int n, int f0, int f1);
void doc_insert_key(Doc *d, Layer **ls, int n, int f, bool blank);
void doc_clear_key(Doc *d, Layer **ls, int n, int f);
void doc_set_tween(Doc *d, Layer **ls, int n, int f0, int f1, u8 kind);

// files
bool doc_save(Doc *d, const char *path);
void hist_set_limit(int n);

// camera: the first visible camera layer of the scene frames the output (export, "view through camera")
Layer *doc_camera_layer(Doc *d);
bool doc_camera_at(Doc *d, int frame, float cam[4]);   // false: no camera
void doc_camera_default(const Doc *d, float cam[4]);
Mat doc_camera_matrix(const Doc *d, const float cam[4]);   // stage -> output frame

// sounds live in a bank for the whole session (undo snapshots share them); see audio/audio.c
typedef struct { int id; char name[64]; u8 *data; u32 size; float *pcm; int nframes, rate; float *peaks; int npeaks; } Sound;
#define SOUND_PEAK 256   // samples per waveform peak
int sound_add(const char *name, const u8 *data, u32 size, char *err, int cap);   // decodes; 0 on failure
Sound *sound_get(int id);
Doc *doc_load(const char *path, char *err, int errcap);

// bitmaps live in a bank for the whole session too (doc/bitmap.c); px is premultiplied RGBA
typedef struct {
    int id; char name[64]; int w, h;
    u8 *px;
    u8 *data; u32 size;   // the image file kept for saving (PNG or JPEG); made from px on first use
    bool smooth;          // smoothing when scaled (off: pixel art)
    u32 img, view;        // GPU texture, made by the renderer on first use
} Bitmap;
int bitmap_add_file(const char *name, const u8 *data, u32 size, char *err, int cap);   // PNG, JPEG, BMP, GIF, TGA, PSD
int bitmap_add_pixels(const char *name, int w, int h, u8 *premul_rgba, bool smooth);     // takes the pixels
Bitmap *bitmap_get(int id);
const u8 *bitmap_encoded(Bitmap *b, u32 *size);
int doc_add_bitmap(Doc *d, int id);          // into the library (once); returns id
bool doc_delete_bitmap(Doc *d, int id);      // false: still placed somewhere
static inline bool item_placed(const Item *it) { return it->kind == IT_INSTANCE || it->kind == IT_BITMAP; }

// undo / redo (whole-document snapshots), kept per document tab
typedef struct History { Doc **undo, **redo; } History;
void hist_bind(History *h);   // the steps hist_* work on (NULL: a spare set)
void hist_free(History *h);
void hist_commit(Doc *d);
Doc *hist_undo(Doc *d);   // returns the document to use (or NULL if nothing to undo)
Doc *hist_redo(Doc *d);
void hist_clear(void);
