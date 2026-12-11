#ifndef VX_MOBILE_MODEL_H
#define VX_MOBILE_MODEL_H
#include "doc/doc.h"
#include "brush/brush.h"
#include "brush/smart_shape.h"

typedef struct {
    Doc *doc;
    History history;
    Builder brush;
    SmartShape smart;
    Mat input_space;
    int stroke_layer, stroke_frame;
} MobileDoc;

MobileDoc *mobile_create(void);
void mobile_destroy(MobileDoc *m);
void mobile_replace(MobileDoc *m, Doc *d);
enum { MOBILE_BRUSH_SKETCH, MOBILE_BRUSH_INK, MOBILE_BRUSH_MARKER };
typedef struct {
    const char *name, *detail;
    int group;
    BrushOpts options;
    float alpha;
} MobileBrushPreset;

int mobile_preset_count(void);
const MobileBrushPreset *mobile_preset(int id);
BrushOpts mobile_preset_options(int id, float size, Color color, bool erase);
bool mobile_brush_start(MobileDoc *m, int preset, float size, Color color, bool erase,
                        bool smart, float unit, double now);
bool mobile_brush_sample(MobileDoc *m, float x, float y, float pressure, double now);
int mobile_smart_tick(MobileDoc *m, double now); // 0 snapped, positive ms remaining, -1 idle
bool mobile_brush_finish(MobileDoc *m, bool commit);
bool mobile_seek(MobileDoc *m, int frame);
bool mobile_undo(MobileDoc *m, bool redo);
bool mobile_new_frame(MobileDoc *m, bool copy);
bool mobile_place_symbol(MobileDoc *m, int sym, float x, float y);
bool mobile_place_bitmap(MobileDoc *m, int id, float x, float y);
bool mobile_pick_frame(MobileDoc *m, int item, int variant);
int mobile_last_frame(MobileDoc *m);
void mobile_path_setup(MobileDoc *m);
void mobile_scene(MobileDoc *m, int frame, int32_t **packet);
void mobile_live(MobileDoc *m, int32_t **packet);
void mobile_brush_preview(int preset, int32_t **packet);

#endif
