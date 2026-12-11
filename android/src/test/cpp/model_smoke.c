#undef NDEBUG
#include <assert.h>
#include "model.h"

static void brushes(void) {
    assert(mobile_preset_count()>=6);
    int seen=0;
    for (int id=0;id<mobile_preset_count();id++) {
        const MobileBrushPreset *p=mobile_preset(id);
        seen|=1<<p->group;
        int32_t *preview=NULL;mobile_brush_preview(id,&preview);
        assert(arrlen(preview)>6 && (int)((u32)preview[1]>>24)==(int)lroundf(p->alpha*255));
        assert((p->options.tip==TIP_ROUND)==(preview[0]==3));
        if (p->options.tip!=TIP_ROUND) assert(preview[0]==6 && preview[4]==(p->options.tip==TIP_SQUARE));
        arrfree(preview);
        MobileDoc *m=mobile_create();
        assert(mobile_brush_start(m,id,30,hex(0x541931),false,false,1,0));
        assert(mobile_brush_sample(m,50,80,.1f,0) && !mobile_brush_finish(m,false));
        assert(!mobile_undo(m,false));
        assert(!arrlen(doc_drawing_at(m->doc,doc_active(m->doc),1)->items));
        assert(mobile_brush_start(m,id,30,hex(0x541931),false,false,1,0));
        for (int i=0;i<8;i++) assert(mobile_brush_sample(m,30+10*i,70,.1f,0));
        for (int i=8;i<17;i++) assert(mobile_brush_sample(m,30+10*i,70,.93f,0));
        assert(mobile_brush_finish(m,true));
        Item *it=&doc_drawing_at(m->doc,doc_active(m->doc),1)->items[0];
        assert(it->tip==p->options.tip && it->angle==p->options.angle && col_rgb(it->color)==0x541931);
        float lo=1e6f,hi=0;
        for(int i=1;i+1<arrlen(it->pts);i++) { lo=MIN(lo,it->pts[i].r);hi=MAX(hi,it->pts[i].r); }
        if (p->options.pressure) assert(hi>lo*1.35f);
        else assert(fabsf(arrlast(it->pts).r-it->pts[0].r)<.01f);
        int32_t *before=NULL,*after=NULL;
        char err[160];
        mobile_scene(m,1,&before);
        assert(doc_save(m->doc,"mobile-brush-test.vxa"));
        Doc *open=doc_load("mobile-brush-test.vxa",err,sizeof(err));assert(open);remove("mobile-brush-test.vxa");
        mobile_replace(m,open);mobile_scene(m,1,&after);
        assert(arrlen(before)==arrlen(after)&&!memcmp(before,after,arrlen(before)*sizeof(*before)));
        arrfree(before);arrfree(after);mobile_destroy(m);
    }
    assert(seen==7);
}

static void smart_hold(void) {
    for(int enabled=0;enabled<=1;enabled++) {
        MobileDoc *m=mobile_create();
        assert(mobile_brush_start(m,0,20,hex(0x302342),false,enabled,1,100));
        for(int i=0;i<30;i++)
            assert(mobile_brush_sample(m,60+4*i,80+1.1f*sinf(i*.4f),.1f+i*.027f,100+10*i));
        assert(mobile_smart_tick(m,869)==(enabled?1:-1));
        assert(mobile_smart_tick(m,870)==(enabled?0:-1));
        assert(!!m->smart.fit.kind==enabled);
        assert(!arrlen(doc_drawing_at(m->doc,doc_active(m->doc),1)->items));
        assert(mobile_brush_finish(m,true));
        Item *stroke=&doc_drawing_at(m->doc,doc_active(m->doc),1)->items[0];
        assert(!!(stroke->flags&ITF_LINEAR)==enabled);
        assert(mobile_undo(m,false) && !mobile_undo(m,false));
        mobile_destroy(m);
    }
}
int main(void) {
    brushes();smart_hold();
    MobileDoc *m=mobile_create();
    assert(m && mobile_last_frame(m)==1);
    assert(mobile_brush_start(m,0,20,hex(0x302342),false,false,1,0));
    assert(mobile_brush_sample(m,50,50,.12f,0));
    int32_t *p=NULL;
    mobile_scene(m,1,&p);
    assert(!p);
    mobile_live(m,&p);
    assert(arrlen(p)==7);arrfree(p);
    for(int i=1;i<=16;i++) assert(mobile_brush_sample(m,50+i*10,50,.12f+i*.05f,0));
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
    puts("PASS: six real brush profiles and previews, pressure, snapshots, duplicate/blank frames, posed drawing packets, Graphic switch timing and VXA rig/audio roundtrip");
}
