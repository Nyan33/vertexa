#include <jni.h>
#include "model.h"
#include "doc/text.h"

#define J(ret,name) JNIEXPORT ret JNICALL Java_com_vertexa_mobile_NativeDoc_##name
static MobileDoc *doc(jlong h) { return (MobileDoc *)(intptr_t)h; }
static Color color(jint c) { return rgba((c>>16)&255,(c>>8)&255,c&255,(u32)c>>24); }
static jint argb(Color c) { return (jint)((c&0xff000000u)|col_rgb(c)); }
static jintArray ints(JNIEnv *e,const jint *data,int n) {
    jintArray a=(*e)->NewIntArray(e,n);
    if (a && n) (*e)->SetIntArrayRegion(e,a,0,n,data);
    return a;
}
static jstring label(JNIEnv *e,const char *s) {
    jchar tmp[160];int n=0;
    for (int c; n+1<COUNT(tmp) && (c=text_utf8_next(&s));) {
        if (c<0x10000) tmp[n++]=(jchar)c;
        else { c-=0x10000;tmp[n++]=0xd800+(c>>10);tmp[n++]=0xdc00+(c&1023); }
    }
    return (*e)->NewString(e,tmp,n);
}
J(jlong,nCreate)(JNIEnv *e,jclass c) { return (jlong)(intptr_t)mobile_create(); }
J(void,nFree)(JNIEnv *e,jclass c,jlong h) { mobile_destroy(doc(h)); }
J(void,nReset)(JNIEnv *e,jclass c,jlong h,jboolean demo) {
    Doc *d=demo?rig_demo_doc():doc_new();
    if (!demo) d->scene.len=1;
    mobile_replace(doc(h),d);
}
J(jstring,nLoad)(JNIEnv *e,jclass c,jlong h,jstring path) {
    const char *p=(*e)->GetStringUTFChars(e,path,NULL);
    if (!p) return NULL;
    char err[160]={0};
    Doc *d=doc_load(p,err,sizeof(err));
    (*e)->ReleaseStringUTFChars(e,path,p);
    if (!d) return label(e,*err?err:"Could not open project");
    mobile_replace(doc(h),d);
    return NULL;
}
J(jboolean,nSave)(JNIEnv *e,jclass c,jlong h,jstring path) {
    const char *p=(*e)->GetStringUTFChars(e,path,NULL);
    if (!p) return false;
    bool ok=doc_save(doc(h)->doc,p);
    (*e)->ReleaseStringUTFChars(e,path,p);
    return ok;
}
J(jintArray,nInfo)(JNIEnv *e,jclass c,jlong h) {
    MobileDoc *m=doc(h);Doc *d=m->doc;
    return ints(e,(jint[]){d->w,d->h,d->scene.frame,mobile_last_frame(m),d->fps,d->scene.active,
                argb(d->bg),arrlen(m->history.undo)>0,arrlen(m->history.redo)>0,
                (int)d->version,(int)arrlen(d->bones)},11);
}
J(jintArray,nKeys)(JNIEnv *e,jclass c,jlong h) {
    Doc *d=doc(h)->doc;Layer *l=doc_active(d);
    jint *out=NULL;
    for(int i=0;l && i<arrlen(l->keys);i++) arrput(out,l->keys[i].f*(l->keys[i].d<0?-1:1));
    jintArray result=ints(e,out,(int)arrlen(out));arrfree(out);return result;
}
J(jboolean,nSeek)(JNIEnv *e,jclass c,jlong h,jint f) { return mobile_seek(doc(h),f); }
J(jboolean,nUndo)(JNIEnv *e,jclass c,jlong h,jboolean redo) { return mobile_undo(doc(h),redo); }
J(jboolean,nFrame)(JNIEnv *e,jclass c,jlong h,jboolean copy) { return mobile_new_frame(doc(h),copy); }
J(jint,nBrushCount)(JNIEnv *e,jclass c) { return mobile_preset_count(); }
J(jint,nBrushGroup)(JNIEnv *e,jclass c,jint id) { return mobile_preset(id)->group; }
J(jstring,nBrushName)(JNIEnv *e,jclass c,jint id,jboolean detail) {
    const MobileBrushPreset *p=mobile_preset(id);
    return label(e,detail?p->detail:p->name);
}
J(jintArray,nBrushPreview)(JNIEnv *e,jclass c,jint id) {
    int32_t *p=NULL;
    mobile_brush_preview(id,&p);
    jintArray a=ints(e,p,(int)arrlen(p));arrfree(p);return a;
}
J(jboolean,nStart)(JNIEnv *e,jclass c,jlong h,jint preset,jfloat width,jint col,jboolean erase,
                   jboolean smart,jfloat unit,jlong now) {
    return mobile_brush_start(doc(h),preset,width,color(col),erase,smart,unit,(double)now);
}
J(jboolean,nSample)(JNIEnv *e,jclass c,jlong h,jfloat x,jfloat y,jfloat p,jlong now) {
    return mobile_brush_sample(doc(h),x,y,p,(double)now);
}
J(jint,nSmartTick)(JNIEnv *e,jclass c,jlong h,jlong now) { return mobile_smart_tick(doc(h),(double)now); }
J(jboolean,nFinish)(JNIEnv *e,jclass c,jlong h,jboolean commit,jlong now) {
    MobileDoc *m=doc(h);
    if(commit) mobile_smart_tick(m,(double)now);
    return mobile_brush_finish(m,commit);
}
J(jintArray,nScene)(JNIEnv *e,jclass c,jlong h,jint f,jboolean live) {
    int32_t *p=NULL;
    if (live) mobile_live(doc(h),&p); else mobile_scene(doc(h),f,&p);
    jintArray a=ints(e,p,(int)arrlen(p));arrfree(p);return a;
}
J(jintArray,nLayers)(JNIEnv *e,jclass c,jlong h) {
    Doc *d=doc(h)->doc;jint *out=NULL;
    for (int i=0;i<arrlen(d->scene.layers);i++) {
        Layer *l=&d->scene.layers[i];
        arrput(out,l->id);arrput(out,l->type);arrput(out,l->hidden);arrput(out,l->locked);
    }
    jintArray a=ints(e,out,(int)arrlen(out));arrfree(out);return a;
}
J(jstring,nLayerName)(JNIEnv *e,jclass c,jlong h,jint id) {
    Layer *l=doc_layer(doc(h)->doc,id);
    return label(e,l?l->name:"Layer");
}
J(jboolean,nLayer)(JNIEnv *e,jclass c,jlong h,jint id,jint op) {
    MobileDoc *m=doc(h);Doc *d=m->doc;
    Layer *l=doc_layer(d,id);
    mobile_brush_finish(m,false);
    mobile_path_setup(m);
    if (op==2) {
        hist_commit(d);l=doc_add_layer(d,LT_VECTOR,NULL);d->scene.active=l->id;return true;
    }
    if (!l) return false;
    if (op==0) { d->scene.active=id;return true; }
    hist_commit(d);
    if (op==1) l->hidden=!l->hidden;else l->locked=!l->locked;
    doc_touch(d);
    return true;
}
J(jintArray,nAssets)(JNIEnv *e,jclass c,jlong h) {
    Doc *d=doc(h)->doc;jint *out=NULL;
    for(int i=0;i<arrlen(d->symbols);i++) arrput(out,d->symbols[i].id);
    for(int i=0;i<arrlen(d->bitmaps);i++) arrput(out,-d->bitmaps[i]);
    jintArray a=ints(e,out,(int)arrlen(out));arrfree(out);return a;
}
J(jstring,nAssetName)(JNIEnv *e,jclass c,jlong h,jint id) {
    Symbol *s=id>0?doc_symbol(doc(h)->doc,id):NULL;
    Bitmap *bm=id<0?bitmap_get(-id):NULL;
    return label(e,s?s->name:bm?bm->name:"Asset");
}
J(jint,nImportImage)(JNIEnv *e,jclass c,jlong h,jbyteArray bytes) {
    int n=(*e)->GetArrayLength(e,bytes);
    if (n<1 || n>16000000) return 0;
    jbyte *p=(*e)->GetByteArrayElements(e,bytes,NULL);
    if (!p) return 0;
    char err[100];int id=bitmap_add_file("Imported image",(u8*)p,(u32)n,err,sizeof(err));
    (*e)->ReleaseByteArrayElements(e,bytes,p,JNI_ABORT);
    if (!id) return 0;
    MobileDoc *m=doc(h);mobile_path_setup(m);hist_commit(m->doc);
    doc_add_bitmap(m->doc,id);
    return id;
}
J(jboolean,nPlace)(JNIEnv *e,jclass c,jlong h,jint id,jfloat x,jfloat y) {
    return id>0?mobile_place_symbol(doc(h),id,x,y):mobile_place_bitmap(doc(h),-id,x,y);
}
J(jintArray,nBitmap)(JNIEnv *e,jclass c,jint id) {
    Bitmap *b=bitmap_get(id);
    if (!b || b->w<1 || b->h<1 || (i64)b->w*b->h>16000000) return NULL;
    int n=b->w*b->h; jint *p=malloc((size_t)(n+2)*sizeof(jint));
    if (!p) return NULL;
    p[0]=b->w;p[1]=b->h;
    for (int i=0;i<n;i++) {
        const u8 *v=b->px+i*4;u32 a=v[3];
        p[i+2]=a?(jint)((a<<24)|(MIN(255u,v[0]*255u/a)<<16)|(MIN(255u,v[1]*255u/a)<<8)
                           |MIN(255u,v[2]*255u/a)):0;
    }
    jintArray a=ints(e,p,n+2);free(p);return a;
}
J(jintArray,nPickers)(JNIEnv *e,jclass c,jlong h) {
    Doc *d=doc(h)->doc;int f=d->scene.frame;
    Layer *l=doc_active(d);Key *k=l?doc_key_for(l,f):NULL;
    Drawing *dr=l?doc_drawing_at(d,l,f):NULL;
    jint *out=NULL;
    for(int i=0;dr && i<arrlen(dr->items);i++) if (doc_can_pick_symbol_frame(d,l,f,i,true)) {
        Item *it=&dr->items[i];arrput(out,i);arrput(out,it->sym);
        arrput(out,symbol_frame(d,it,f-k->f));arrput(out,doc_symbol_len(d,it->sym));
    }
    jintArray a=ints(e,out,(int)arrlen(out));arrfree(out);return a;
}
J(jstring,nVariant)(JNIEnv *e,jclass c,jlong h,jint sym,jint f) {
    return label(e,doc_symbol_frame_label(doc(h)->doc,sym,f));
}
J(jboolean,nPick)(JNIEnv *e,jclass c,jlong h,jint item,jint f) { return mobile_pick_frame(doc(h),item,f); }
