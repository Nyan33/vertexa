// Exercise the real .sut import with SQLite, without starting the app or writing user presets.
#define STB_DS_IMPLEMENTATION
#include "io/sut.c"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); } } while (0)
App app;
static int tip_adds;
static int selected = -1;
bool font_covers(const char *text) { return text[0] != 0; }
bool app_tool_paints(char tool) { return tool == 'B' || tool == 'E' || tool == 'Y'; }
float curve_eval(const Curve *c, float p) { return p == 0 ? c->y[0] : c->y[c->n - 1]; }
void app_brush_name(char *out, int cap, const char *base) {
    snprintf(out, (size_t)cap, "%s", base);
    for (ptrdiff_t i = 0; i < arrlen(app.presets); i++)
        if (!strcmp(base, app.presets[i].name)) snprintf(out, (size_t)cap, "%.40s 2", base);
}
void app_add_preset(const BrushPreset *p) { arrput(app.presets, *p); }
void app_apply_preset(int i) { selected = i; }
bool tipimg_add(const char *base, const u8 *png, size_t size, char *out, int cap) {
    static const u8 sig[] = {137, 80, 78, 71, 13, 10, 26, 10};
    CHECK(size >= sizeof(sig) && !memcmp(png, sig, sizeof(sig)));
    tip_adds++;
    snprintf(out, (size_t)cap, "%s", base);
    return true;
}

static void fixture(const char *path) {
    remove(path);
    sqlite3 *db = NULL;
    int (*exec)(sqlite3 *, const char *, void *, void *, char **);
    CHECK(sq_load() && sym(&exec, "sqlite3_exec"));
    CHECK(!SQ.open_v2(path, &db, 2 | 4, NULL));
    CHECK(!exec(db,
        "CREATE TABLE Node(NodeName TEXT,NodeVariantID INTEGER);"
        "INSERT INTO Node VALUES('Solo',1),('Solo',2);"
        "CREATE TABLE Variant(VariantID INTEGER,BrushSize REAL,BrushUseRevision INTEGER,BrushRevision INTEGER,"
        "Opacity INTEGER, BrushFlow INTEGER, BrushUsePatternImage INTEGER, BrushPatternImageArray BLOB);"
        "INSERT INTO Variant VALUES(1,11,0,90,81,100,1,X'002e003a006d0069007300730069006e0067'),"
        "(2,19,1,25,55,40,1,X'002e003a006d006100740063006800650064');"
        "CREATE TABLE MaterialFile(CatalogPath TEXT,FileData BLOB);", NULL,NULL,NULL));
    unsigned char tar[1024] = {0};
    memcpy(tar,"thumbnail/thumbnail.png",23);
    memcpy(tar+124,"00000000011",11);
    memcpy(tar+512,"\x89PNG\r\n\x1a\n\x7f",9);
    char sql[2200];
    const char prefix[] = "INSERT INTO MaterialFile VALUES('.:matched',X'";
    memcpy(sql,prefix,sizeof(prefix)-1);
    char *to = sql + sizeof(prefix)-1;
    const char hex[] = "0123456789abcdef";
    for (int i = 0; i < (int)sizeof(tar); i++) { *to++ = hex[tar[i] >> 4]; *to++ = hex[tar[i] & 15]; }
    strcpy(to,"');");
    CHECK(!exec(db,sql,NULL,NULL,NULL));
    SQ.close(db);
}

int main(int argc, char **argv) {
    const char *path = "vx-sut-import-regression.sutg";
    fixture(path);
    char msg[256];
    CHECK(import_sut(path,msg,sizeof(msg)));
    CHECK(remove(path) == 0);
    CHECK(tip_adds == 1 && arrlen(app.presets) == 2 && selected == 0 && app.tool == 'B');
    CHECK(strcmp(app.presets[0].name,"Solo") == 0 && strcmp(app.presets[1].name,"Solo 2") == 0);
    CHECK(app.presets[0].img_mode == IMG_NONE && !app.presets[0].tip_image[0]);
    CHECK(app.presets[1].img_mode == IMG_STAMPS && !strcmp(app.presets[1].tip_image,"Solo 2"));
    CHECK(app.presets[0].smoothing == 0 && app.presets[1].smoothing == 25);
    CHECK(app.presets[0].opacity == 81 && app.presets[1].opacity == 55);
    CHECK(strstr(msg,"some tip images weren't available"));
    for (int i = 1; i < argc; i++) {
        CHECK(import_sut(argv[i],msg,sizeof(msg)));
        printf("%s: %s\n",argv[i],msg);
    }
    arrfree(app.presets);
    puts("SUT import regressions passed.");
    return 0;
}
