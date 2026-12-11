#include "platform/platform.h"
#include "doc/doc.h"
#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

FILE *plat_fopen(const char *path,const char *mode) { return fopen(path,mode); }
void plat_remove(const char *path) { remove(path); }
bool plat_replace_file(const char *from,const char *to) { return rename(from,to)==0; }

// Keep existing encoded audio intact on a mobile save even though there is
// no mobile audio transport yet. The desktop sound bank decodes for playback.
static Sound *sounds;
Sound *sound_get(int id) { return id>0 && id<=arrlen(sounds)?&sounds[id-1]:NULL; }
int sound_add(const char *name,const u8 *data,u32 size,char *err,int cap) {
    (void)err;(void)cap;
    if (!data || !size) return 0;
    Sound s={.id=(int)arrlen(sounds)+1,.size=size,.data=malloc(size)};
    if (!s.data) return 0;
    memcpy(s.data,data,size);snprintf(s.name,sizeof(s.name),"%s",name?name:"Sound");
    arrput(sounds,s);
    return s.id;
}
