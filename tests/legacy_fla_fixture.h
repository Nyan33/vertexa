#ifndef VX_LEGACY_FLA_FIXTURE_H
#define VX_LEGACY_FLA_FIXTURE_H

// A small original compound file, generated for tests so no artwork is redistributed.
// It contains two stage keys that share one semitransparent and one opaque pixel.
static void fx_put(u8 *p, u32 v, int bytes) {
    for (int i = 0; i < bytes; i++) p[i] = (u8)(v >> (8 * i));
}
static void fx_byte(u8 **p, int v) { *(*p)++ = (u8)v; }
static void fx_word(u8 **p, int v) { fx_put(*p, (u32)v, 2); *p += 2; }
static void fx_long(u8 **p, u32 v) { fx_put(*p, v, 4); *p += 4; }
static void fx_string(u8 **p, const char *s, bool wide) {
    if (wide) { fx_byte(p, 0xff); fx_word(p, 0xfffe); }
    fx_byte(p, (int)strlen(s));
    for (; *s; s++) { fx_byte(p, *s); if (wide) fx_byte(p, 0); }
}
static void fx_stream_name(u8 **p, const char *s) {
    fx_byte(p, (int)strlen(s));
    for (; *s; s++) fx_word(p, *s);
}
static void fx_class(u8 **p, const char *cls) {
    fx_word(p, 0xffff); fx_word(p, 1); fx_word(p, (int)strlen(cls));
    memcpy(*p, cls, strlen(cls)); *p += strlen(cls);
}
static void fx_matrix(u8 **p, int y) {
    fx_long(p, 65536); fx_long(p, 0); fx_long(p, 0); fx_long(p, 65536);
    fx_long(p, 40); fx_long(p, (u32)y);
}
static void fx_cfb_entry(u8 *p, const char *name, int type, u32 left, u32 right,
                         u32 child, u32 first, u32 size) {
    for (size_t i = 0; i < strlen(name); i++) fx_put(p + i * 2, (u8)name[i], 2);
    fx_put(p + 64, ((u32)strlen(name) + 1) * 2, 2);
    p[66] = (u8)type; p[67] = 1;
    fx_put(p + 68, left, 4); fx_put(p + 72, right, 4); fx_put(p + 76, child, 4);
    fx_put(p + 116, first, 4); fx_put(p + 120, size, 4);
}
static void fx_write_bitmap_fla(const char *path) {
    enum { SEC = 512, PAYLOAD = 4096 };
    const u32 none = UINT32_MAX, end = UINT32_MAX - 1;
    const char *scene = "P 1 101", *media = "M 7 100";
    const u8 magic[8] = {0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
    u8 data[3 * SEC + 3 * PAYLOAD] = {0};
    memcpy(data, magic, 8);
    fx_put(data + 24, 62, 2); fx_put(data + 26, 3, 2); fx_put(data + 28, 0xfffe, 2);
    fx_put(data + 30, 9, 2); fx_put(data + 32, 6, 2);
    fx_put(data + 44, 1, 4); fx_put(data + 48, 1, 4); fx_put(data + 56, PAYLOAD, 4);
    fx_put(data + 60, end, 4); fx_put(data + 68, end, 4);
    memset(data + 76, 0xff, SEC - 76); fx_put(data + 76, 0, 4);
    u8 *fat = data + SEC;
    memset(fat, 0xff, SEC);
    fx_put(fat, UINT32_MAX - 2, 4); fx_put(fat + 4, end, 4);
    for (int i = 2; i < 26; i++) fx_put(fat + i * 4, (i - 1) % 8 ? (u32)i + 1 : end, 4);
    u8 *dir = data + 2 * SEC;
    fx_cfb_entry(dir, "Root Entry", 5, none, none, 3, end, 0);
    fx_cfb_entry(dir + 128, "Contents", 2, none, none, none, 2, PAYLOAD);
    fx_cfb_entry(dir + 256, media, 2, none, none, none, 10, PAYLOAD);
    fx_cfb_entry(dir + 384, scene, 2, 2, 1, none, 18, PAYLOAD);

    u8 *p = data + 3 * SEC;
    fx_byte(&p, 0x47);
    fx_stream_name(&p, scene); fx_string(&p, "Scene", true); fx_long(&p, 1); fx_byte(&p, 0);
    fx_stream_name(&p, media); fx_string(&p, "Artwork/Tiny pixels", true); fx_word(&p, 7);
    fx_string(&p, "", true); fx_long(&p, 0); // original path and timestamp
    fx_long(&p, 6); fx_long(&p, 0); fx_long(&p, 0); fx_long(&p, 0); // metadata
    fx_byte(&p, 7); fx_long(&p, 0);
    for (int i = 0; i < 3; i++) fx_string(&p, "", true);
    fx_byte(&p, 0); fx_long(&p, 2);
    fx_string(&p, "", true); fx_string(&p, "", true);
    fx_long(&p, 0); fx_long(&p, 0); fx_long(&p, 0);
    fx_byte(&p, 0); fx_string(&p, "", true); fx_byte(&p, 0); fx_long(&p, 1);
    fx_byte(&p, 4); fx_byte(&p, 1); fx_byte(&p, 50); fx_byte(&p, 1); // enable smoothing

    p = data + 3 * SEC + PAYLOAD;
    fx_byte(&p, 3); fx_byte(&p, 5); fx_word(&p, 8); fx_word(&p, 2); fx_word(&p, 1);
    fx_long(&p, 0); fx_long(&p, 40); fx_long(&p, 0); fx_long(&p, 20);
    const u8 raster[] = {1, 0, 128, 64, 32, 16, 255, 31, 92, 207};
    memcpy(p, raster, sizeof(raster)); // has alpha, uncompressed; ARGB pixels

    p = data + 3 * SEC + 2 * PAYLOAD;
    fx_byte(&p, 0);
    fx_class(&p, "CPicPage"); fx_word(&p, 0); // base revision and flags
    fx_class(&p, "CPicLayer"); fx_word(&p, 0);
    for (int i = 0; i < 2; i++) {
        fx_class(&p, "CPicFrame"); fx_word(&p, 0);
        fx_class(&p, "CPicBitmap"); fx_word(&p, 0); fx_word(&p, 0); // no children
        fx_byte(&p, 2); fx_matrix(&p, 60 + i * 20); fx_word(&p, 7); fx_byte(&p, 0);
        fx_word(&p, 0); // end frame children
        fx_byte(&p, 0); fx_matrix(&p, 0); // frame shape transformation
        fx_byte(&p, 0); fx_long(&p, 0); fx_word(&p, 0); fx_word(&p, 0); fx_byte(&p, 0);
        fx_byte(&p, 1); fx_word(&p, 5 + i * 2); fx_byte(&p, 0); // frame duration and flags
    }
    fx_word(&p, 0); // end layer children
    fx_byte(&p, 1); fx_string(&p, "Pixels", true); fx_byte(&p, 0); fx_byte(&p, 0); fx_word(&p, 0);
    fx_word(&p, 0); // end page children

    FILE *f = fopen(path, "wb");
    assert(f && fwrite(data, 1, sizeof(data), f) == sizeof(data));
    assert(!fclose(f));
}

#endif
