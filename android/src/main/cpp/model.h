#ifndef VX_MOBILE_MODEL_H
#define VX_MOBILE_MODEL_H
#include "doc/doc.h"
#include "brush/brush.h"

typedef struct {
    Doc *doc;
    History history;
    Builder brush;
    Mat input_space;
    int stroke_layer, stroke_frame;
} MobileDoc;

MobileDoc *mobile_create(void);
void mobile_destroy(MobileDoc *m);
void mobile_replace(MobileDoc *m, Doc *d);
bool mobile_brush_start(MobileDoc *m, float size, Color color, bool erase);
bool mobile_brush_sample(MobileDoc *m, float x, float y, float pressure);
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

#endif
