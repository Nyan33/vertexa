// Initial NativeActivity platform slice. No Java drawing UI.
#include "platform/android_input.h"
#include "app/app.h"
#include "sokol/sokol_app.h"
#include <android/native_activity.h>
#include <android/log.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <fnmatch.h>
#include <sys/stat.h>
#include <unistd.h>
#include <pthread.h>
#include <jni.h>
#include <GLES3/gl3.h>

void plat_init(float scale,bool maximize) {(void)scale;(void)maximize;}
void plat_set_scale(float scale) {(void)scale;}
void plat_set_caption(Rect bar,const Rect *holes,int n){(void)bar;(void)holes;(void)n;}
void plat_minimize(void) {}
void plat_toggle_maximize(void) {}
bool plat_maximized(void) {return true;}
void plat_close(void) {
    if(!app_quit_requested())return;
    ANativeActivity *a=(ANativeActivity *)sapp_android_get_native_activity();
    if(a) ANativeActivity_finish(a);
}
void plat_set_title(const char *title) {(void)title;}
void plat_reset_cursor(void) {}
char **plat_argv_utf8(int *argc) {(void)argc;return NULL;}

FILE *plat_fopen(const char *path,const char *mode) {return fopen(path,mode);}
bool plat_mkdirs(const char *dir) {
    char p[2048];
    if(snprintf(p,sizeof(p),"%s",dir)>=(int)sizeof(p)||!p[0]) return false;
    for(char *q=p+1;*q;q++) if(*q=='/') {
        *q=0; if(mkdir(p,0700)&&errno!=EEXIST) return false; *q='/';
    }
    return mkdir(p,0700)==0||errno==EEXIST;
}
bool plat_replace_file(const char *from,const char *to) {return rename(from,to)==0;}
void plat_remove(const char *path) {remove(path);}
bool plat_config_path(const char *file,char *out,int cap) {
    ANativeActivity *a=(ANativeActivity *)sapp_android_get_native_activity();
    if(!a||!a->internalDataPath||cap<1) return false;
    int n=snprintf(out,(size_t)cap,"%s/%s",a->internalDataPath,file?file:"");
    return n>=0&&n<cap;
}
void plat_open_folder(const char *path) {(void)path;app_toast("Private app storage; Android sharing is not available in this preview");}
int plat_list_files(const char *dir,const char *pattern,char (*names)[128],int cap) {
    DIR *d=opendir(dir);
    if(!d) return 0;
    int n=0; struct dirent *e;
    while(n<cap&&(e=readdir(d))) {
        if(e->d_name[0]=='.'||e->d_type==DT_DIR || (pattern&&fnmatch(pattern,e->d_name,0))) continue;
        if(names) snprintf(names[n],128,"%s",e->d_name);
        n++;
    }
    closedir(d);return n;
}
int plat_count_files(const char *dir,const char *pattern) {return plat_list_files(dir,pattern,NULL,INT_MAX);}
enum { SAF_OPEN=9301, SAF_EXPORT=9302 };
static pthread_mutex_t saf_lock=PTHREAD_MUTEX_INITIALIZER;
static struct { int kind; char path[2048],message[160]; } SAF;
static bool saf_pending; // only accessed by the editor thread

JNIEXPORT void JNICALL Java_com_vertexa_mobile_nativeport_VertexaActivity_documentResult(
        JNIEnv *env,jclass clazz,jint kind,jbyteArray path,jstring message) {
    (void)clazz;
    pthread_mutex_lock(&saf_lock);
    SAF.kind=kind;SAF.path[0]=SAF.message[0]=0;
    jsize n=path?(*env)->GetArrayLength(env,path):0;
    if(n>0&&n<sizeof(SAF.path)) {
        (*env)->GetByteArrayRegion(env,path,0,n,(jbyte *)SAF.path);
        SAF.path[n]=0;
    }
    const char *m=message?(*env)->GetStringUTFChars(env,message,NULL):NULL;
    if(m){snprintf(SAF.message,sizeof(SAF.message),"%s",m);(*env)->ReleaseStringUTFChars(env,message,m);}
    pthread_mutex_unlock(&saf_lock);
}
static bool saf_request(int kind,const char *path,const char *name) {
    if(saf_pending){app_toast("Finish the current Android document request first");return false;}
    ANativeActivity *a=(ANativeActivity *)sapp_android_get_native_activity();
    if(!a)return false;
    JNIEnv *env=NULL;
    jint rc=(*a->vm)->GetEnv(a->vm,(void **)&env,JNI_VERSION_1_6);
    bool attached=rc==JNI_EDETACHED;
    if((attached&&(*a->vm)->AttachCurrentThread(a->vm,&env,NULL)!=JNI_OK) || (!attached&&rc!=JNI_OK))return false;
    bool ok=false;
    if((*env)->PushLocalFrame(env,6)==0) {
        jclass activity=(*env)->GetObjectClass(env,a->clazz);
        jmethodID method=activity?(*env)->GetMethodID(env,activity,"requestDocument","(I[B[B)V"):NULL;
        jbyteArray p=method?(*env)->NewByteArray(env,strlen(path)):NULL;
        jbyteArray n=p?(*env)->NewByteArray(env,strlen(name)):NULL;
        if(p&&n) {
            (*env)->SetByteArrayRegion(env,p,0,strlen(path),(const jbyte *)path);
            (*env)->SetByteArrayRegion(env,n,0,strlen(name),(const jbyte *)name);
            (*env)->CallVoidMethod(env,a->clazz,method,kind,p,n);
            ok=!(*env)->ExceptionCheck(env);
        }
        (*env)->PopLocalFrame(env,NULL);
    }
    if((*env)->ExceptionCheck(env))(*env)->ExceptionClear(env);
    if(attached)(*a->vm)->DetachCurrentThread(a->vm);
    if(ok)saf_pending=true;
    else app_toast("Android document picker could not be opened");
    return ok;
}
void vx_android_poll_documents(void) {
    int kind;char path[sizeof(SAF.path)],m[sizeof(SAF.message)];
    pthread_mutex_lock(&saf_lock);
    kind=SAF.kind;
    if(kind){memcpy(path,SAF.path,sizeof(path));memcpy(m,SAF.message,sizeof(m));SAF.kind=0;}
    pthread_mutex_unlock(&saf_lock);
    if(!kind)return;
    saf_pending=false;
    if(kind==SAF_OPEN&&path[0]){
        if(app_open_path(path))app_toast("Opened a local working copy. Original file unchanged.");
        else plat_remove(path); // an unreadable working copy should not accumulate
    } else if(m[0]) app_toast("%s",m);
}
void vx_android_export_copy(void) {
    if(!app.doc||app.home)return;
    if(saf_pending){app_toast("Finish the current Android document request first");return;}
    if(text_editing())text_finish(true);
    char path[1200],name[120];
    if(!plat_config_path("export-vxa-XXXXXX",path,sizeof(path)))return;
    int fd=mkstemp(path);
    if(fd<0) {app_toast("Could not stage a VXA copy");return;}
    close(fd);
    if(!doc_save(app.doc,path)) {
        plat_remove(path);app_toast("Could not stage a VXA copy");return;
    }
    snprintf(name,sizeof(name),"%.96s.vxa",app.doc->name[0]?app.doc->name:"Untitled");
    for(char *p=name;*p;p++)if(*p=='/'||*p=='\\'||*p==':'||(u8)*p<32)*p='-';
    if(!saf_request(SAF_EXPORT,path,name))plat_remove(path);
}
bool plat_open_dialog(char *out,int cap,const char *desc,const char *patterns) {
    (void)out;(void)cap;(void)desc;
    if(patterns&&strstr(patterns,"*.vxa"))saf_request(SAF_OPEN,"","");
    else app_toast("Only the VXA project picker is available in this Android preview");
    return false; // async; vx_android_poll_documents runs the editor continuation
}
bool plat_save_dialog(char *out,int cap,const char *desc,const char *ext,const char *name) {
    (void)desc;
    if(strcmp(ext,"vxa")) {app_toast("Save picker is not available in this native preview");return false;}
    char dir[1200],safe[80],file[140];
    if(!plat_config_path("projects",dir,sizeof(dir))||!plat_mkdirs(dir)) return false;
    snprintf(safe,sizeof(safe),"%s",name&&name[0]?name:"Untitled");
    for(char *p=safe;*p;p++) if(strchr("/\\:",*p)||(u8)*p<32)*p='-';
    for(int i=1;i<=10000;i++){
        if(i==1) snprintf(file,sizeof(file),"projects/%s.vxa",safe);
        else snprintf(file,sizeof(file),"projects/%s-%d.vxa",safe,i);
        if(!plat_config_path(file,out,cap))return false;
        struct stat st;
        if(stat(out,&st)!=0) return errno==ENOENT;
    }
    return false;
}
bool plat_pick_folder(char *out,int cap,const char *title) {
    (void)out;(void)cap;(void)title;
    app_toast("Android export folder picker is not available in this preview");return false;
}
bool plat_capture_png(const char *path) {(void)path;return false;}
int plat_gpu_preference(void) {return 0;}
bool plat_set_gpu_preference(int pref) {(void)pref;return false;}
bool plat_gpu_info(char *name,int cap,double *vram) {
    const char *s=(const char *)glGetString(GL_RENDERER);
    if(!s||cap<1)return false;
    snprintf(name,(size_t)cap,"%s",s);if(vram)*vram=0;return true;
}
void plat_pen_log_open(void){}
bool plat_pen_logging(void){return false;}
void plat_pen_log(const char *fmt,...){(void)fmt;}

Doc *import_xfl(const char *path,char *msg,int cap) {
    (void)path;snprintf(msg,(size_t)cap,"Flash import is not enabled in the Android native preview");return NULL;
}
bool import_sut(const char *path,char *msg,int cap) {
    (void)path;snprintf(msg,(size_t)cap,"Clip Studio brush import is not enabled in the Android native preview");return false;
}
