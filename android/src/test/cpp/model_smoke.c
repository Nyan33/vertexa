#undef NDEBUG
#include <assert.h>
#include "model.h"

int main(void) {
    MobileDoc *m=mobile_create();
    assert(m && mobile_last_frame(m)==1);
    assert(mobile_brush_start(m,20,hex(0x302342),false));
    assert(mobile_brush_sample(m,50,50,.12f));
    int32_t *p=NULL;
    mobile_scene(m,1,&p);
    assert(!p);
    mobile_live(m,&p);
    assert(arrlen(p)==7);arrfree(p);
    for(int i=1;i<=16;i++) assert(mobile_brush_sample(m,50+i*10,50,.12f+i*.05f));
    assert(mobile_brush_finish(m,true));
    Layer *l=doc_active(m->doc);
    Stroke *st=&doc_drawing_at(m->doc,l,1)->items[0];
    assert(arrlast(st->pts).r>3*st->pts[0].r);
    mobile_scene(m,1,&p);assert(arrlen(p)>6);
    assert(mobile_new_frame(m,true));
    int32_t *copy=NULL;mobile_scene(m,2,&copy);
    assert(arrlen(p)==arrlen(copy) && !memcmp(p,copy,arrlen(p)*sizeof(*p)));
    arrfree(p);arrfree(copy);
    assert(mobile_new_frame(m,false));
    assert(!doc_drawing_at(m->doc,l,3));
    assert(mobile_undo(m,false) && mobile_undo(m,false));
    assert(mobile_last_frame(m)==1 && mobile_undo(m,false));
    assert(!arrlen(doc_drawing_at(m->doc,doc_active(m->doc),1)->items));
    assert(mobile_undo(m,true));

    Doc *d=rig_demo_doc();
    mobile_replace(m,d);
    int32_t *a=NULL,*b=NULL;
    mobile_scene(m,24,&a);mobile_scene(m,35,&b);
    assert(arrlen(a)>0 && arrlen(b)>0);
    assert(arrlen(a)!=arrlen(b) || memcmp(a,b,arrlen(a)*sizeof(*a)));
    arrfree(a);arrfree(b);
    for(int i=0;i<arrlen(d->scene.layers);i++) if(!strcmp(d->scene.layers[i].name,"Eyes - Graphic symbol"))
        d->scene.active=d->scene.layers[i].id;
    assert(mobile_seek(m,20) && mobile_pick_frame(m,0,1));
    l=doc_active(d);
    assert(doc_drawing_at(d,l,19)->items[0].first==2 && doc_drawing_at(d,l,20)->items[0].first==1);
    // Mobile playback does not decode audio, but it does not strip it from .vxa.
    const u8 encoded[]={82,73,70,70,36,0,0,0,87,65,86,69};
    int sound=sound_add("Example audio",encoded,sizeof(encoded),NULL,0);
    l=doc_add_layer(d,LT_AUDIO,"Music");l->sound=sound;l->sound_frame=3;
    assert(doc_save(d,"mobile-model-smoke.vxa"));
    char err[160];
    Doc *open=doc_load("mobile-model-smoke.vxa",err,sizeof(err));
    assert(open);remove("mobile-model-smoke.vxa");
    int id=0;
    for(int i=0;i<arrlen(open->scene.layers);i++) if(open->scene.layers[i].type==LT_AUDIO) id=open->scene.layers[i].sound;
    assert(id && sound_get(id)->size==sizeof(encoded) && !memcmp(sound_get(id)->data,encoded,sizeof(encoded)));
    assert(arrlen(open->bones)==arrlen(d->bones) && arrlen(open->warps)==arrlen(d->warps));
    doc_free(open);mobile_destroy(m);
    puts("PASS: shared brush pressure, snapshots, duplicate/blank frames, posed drawing packets, Graphic switch timing and VXA rig/audio roundtrip");
}
