#include "doc/text.h"
#include "assets.h"
#include "stb/stb_truetype.h"

const char *TEXT_FONT_NAMES[TEXT_FONT_COUNT] = {"Inter", "Inter Semibold", "JetBrains Mono"};
static const int FILES[TEXT_FONT_COUNT] = {FONT_FILE_INTER_REGULAR, FONT_FILE_INTER_SEMIBOLD, FONT_FILE_MONO_REGULAR};

int text_utf8_next(const char **s) {
    const u8 *p = (const u8 *)*s;
    int a = *p;
    if (!a) return 0;
    *s += 1;
    if (a < 0x80) return a;
    int n = a >= 0xc2 && a <= 0xdf ? 2 : a >= 0xe0 && a <= 0xef ? 3 : a >= 0xf0 && a <= 0xf4 ? 4 : 0;
    if (!n) return 0xfffd;
    int cp = a & (0x7f >> n);
    for (int i = 1; i < n; i++) {
        if ((p[i] & 0xc0) != 0x80) return 0xfffd;
        cp = cp * 64 + (p[i] & 63);
    }
    if ((n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff)) return 0xfffd;
    *s += n - 1;
    return cp;
}

int text_utf8_encode(int cp, char out[4]) {
    if (cp <= 0 || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return 0;
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xc0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) {
        out[0] = (char)(0xe0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 63)); out[2] = (char)(0x80 | (cp & 63)); return 3;
    }
    out[0] = (char)(0xf0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 63));
    out[2] = (char)(0x80 | ((cp >> 6) & 63)); out[3] = (char)(0x80 | (cp & 63));
    return 4;
}

static V2 vmid(V2 a, V2 b) { return v2((a.x + b.x) * .5f, (a.y + b.y) * .5f); }
static float flat_sq(V2 a, V2 b, V2 p) {
    float x = b.x - a.x, y = b.y - a.y, xx = p.x - a.x, yy = p.y - a.y;
    float len2 = x * x + y * y;
    float t = len2 > 0 ? clampf((xx * x + yy * y) / len2, 0, 1) : 0;
    xx -= t * x; yy -= t * y;
    return xx * xx + yy * yy;
}

static void quad(V2 **poly, V2 a, V2 c, V2 b, float eps2, int level) {
    if (level >= 8 || flat_sq(a, b, c) <= eps2) { arrput(*poly, b); return; }
    V2 ac = vmid(a, c), cb = vmid(c, b), q = vmid(ac, cb);
    quad(poly, a, ac, q, eps2, level + 1);
    quad(poly, q, cb, b, eps2, level + 1);
}

static void cubic(V2 **poly, V2 a, V2 c, V2 d, V2 b, float eps2, int level) {
    if (level >= 8 || MAX(flat_sq(a, b, c), flat_sq(a, b, d)) <= eps2) { arrput(*poly, b); return; }
    V2 ac = vmid(a, c), cd = vmid(c, d), db = vmid(d, b);
    V2 p = vmid(ac, cd), q = vmid(cd, db), center = vmid(p, q);
    cubic(poly, a, ac, p, center, eps2, level + 1);
    cubic(poly, center, q, db, b, eps2, level + 1);
}

static void finish_contour(V2 **poly, int **starts, int start) {
    int end = (int)arrlen(*poly);
    if (start < end - 1 && (*poly)[start].x == (*poly)[end - 1].x && (*poly)[start].y == (*poly)[end - 1].y) {
        // stb_ds evaluates its length argument more than once.
        --end;
        arrsetlen(*poly, end);
    }
    if (end - start >= 3) arrput(*starts, start);
    else if (end != start) arrsetlen(*poly, start);
}

bool text_rebuild(Item *it, const char *text, int font, float size) {
    if (!it || it->kind != IT_TEXT || !text || !*text || strlen(text) >= TEXT_CAP ||
        font < 0 || font >= TEXT_FONT_COUNT || !(size >= 2 && size <= 1024)) return false;
    const unsigned char *data = asset_fonts()[FILES[font]].data;
    stbtt_fontinfo face;
    if (!data || !stbtt_InitFont(&face, data, stbtt_GetFontOffsetForIndex(data, 0))) return false;
    float scale = stbtt_ScaleForMappingEmToPixels(&face, size);
    int ascent, descent, gap, space;
    stbtt_GetFontVMetrics(&face, &ascent, &descent, &gap);
    stbtt_GetCodepointHMetrics(&face, ' ', &space, NULL);
    float baseline = (float)ascent, x = 0;
    int prev = -1;
    V2 *poly = NULL;
    int *starts = NULL;
    const char *s = text;
    int cp;
    while ((cp = text_utf8_next(&s))) {
        if (cp == '\r') continue;
        if (cp == '\n') { x = 0; baseline += ascent - descent + gap; prev = -1; continue; }
        if (cp == '\t') { x += 4 * (float)space; prev = -1; continue; }
        if (cp < 32 || cp == 127) continue;
        int glyph = stbtt_FindGlyphIndex(&face, cp);
        if (prev >= 0) x += stbtt_GetGlyphKernAdvance(&face, prev, glyph);
        stbtt_vertex *verts = NULL;
        int n = stbtt_GetGlyphShape(&face, glyph, &verts);
        int start = (int)arrlen(poly);
        V2 at = {0};
        for (int i = 0; i < n; i++) {
            stbtt_vertex p = verts[i];
            V2 b = v2(x + p.x, baseline - p.y), c = v2(x + p.cx, baseline - p.cy);
            const float eps2 = 4.f * 4.f; // in font units; vector paths stay sharp at high zoom
            if (p.type == STBTT_vmove) { finish_contour(&poly, &starts, start); start = (int)arrlen(poly); arrput(poly, b); }
            else if (p.type == STBTT_vline) arrput(poly, b);
            else if (p.type == STBTT_vcurve) quad(&poly, at, c, b, eps2, 0);
            else if (p.type == STBTT_vcubic) cubic(&poly, at, c, v2(x + p.cx1, baseline - p.cy1), b, eps2, 0);
            at = b;
        }
        finish_contour(&poly, &starts, start);
        stbtt_FreeShape(&face, verts);
        int advance;
        stbtt_GetGlyphHMetrics(&face, glyph, &advance, NULL);
        x += advance;
        prev = glyph;
    }
    if (!arrlen(starts)) { arrfree(poly); arrfree(starts); return false; }
    for (ptrdiff_t i = 0; i < arrlen(poly); i++) poly[i] = mat_ap(it->m, v2(poly[i].x * scale, poly[i].y * scale));
    size_t bytes = strlen(text) + 1;
    char *copy = malloc(bytes);
    if (!copy) { arrfree(poly); arrfree(starts); return false; }
    memcpy(copy, text, bytes);
    arrfree(it->poly); arrfree(it->starts); free(it->text);
    it->poly = poly; it->starts = starts; it->text = copy;
    it->text_size = size; it->text_font = (u8)font;
    item_bounds(it);
    return true;
}
