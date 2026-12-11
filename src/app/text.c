// Editable point text. The modal edits a draft; Apply creates one undo step.
// The stage/exporter render the committed object's vector contours, not this UI.
#include "app/app.h"
#include "doc/text.h"
#include "sokol/sokol_app.h"

static struct {
    Doc *doc;
    int timeline, layer, frame, item;
    u32 version;
    V2 at;
    float size;
    int font;
    Color color;
    bool open;
    char value[TEXT_CAP], error[96];
    int caret, anchor, top;
    float scroll;
} TE;

static float default_size = 48;
static int default_font;

bool text_window_open(void) { return TE.open; }

static bool text_layer_ok(void) {
    Layer *l = doc_active(app.doc);
    return l && (l->type == LT_VECTOR || l->type == LT_MASK || l->type == LT_GUIDE) && !st_cannot_edit();
}

static Item *text_item_at(int i) {
    Drawing *dr = st_drawing(false);
    return dr && i >= 0 && i < arrlen(dr->items) && dr->items[i].kind == IT_TEXT ? &dr->items[i] : NULL;
}

void text_open(int index, V2 at) {
    if (!text_layer_ok()) { app_toast("%s", st_cannot_edit() ? st_cannot_edit() : "Text needs a vector, mask or guide layer"); return; }
    Item *it = text_item_at(index);
    if (index >= 0 && !it) return;
    if (app.playing) app_play(false);
    memset(&TE, 0, sizeof(TE));
    TE.open = true; TE.doc = app.doc; TE.layer = doc_active(app.doc)->id;
    TE.timeline = doc_editing(app.doc); TE.frame = doc_tl(app.doc)->frame; TE.version = app.doc->version;
    TE.item = index; TE.at = at;
    TE.size = it ? it->text_size : default_size;
    TE.font = it ? it->text_font : default_font;
    TE.color = it ? it->color : col_alpha(app.fill, app.alpha);
    if (it && it->text) snprintf(TE.value, sizeof(TE.value), "%s", it->text);
    TE.caret = TE.anchor = (int)strlen(TE.value);
    ui.focus = ui_id("text-content");
    ui.in.nchars = 0;
    ui_close_popup();
    ui.modal = true;
}

void text_tool(UiResp *re) {
    if (!re->pressed) return;
    V2 p = st_local(ui.in.mouse);
    float tol = 3 * st_unit();
    Drawing *dr = st_drawing(false);
    int hit = -1;
    for (int i = dr ? (int)arrlen(dr->items) - 1 : -1; i >= 0; i--) {
        Item *it = &dr->items[i];
        if (it->kind == IT_TEXT && p.x >= it->bx0 - tol && p.x <= it->bx1 + tol &&
            p.y >= it->by0 - tol && p.y <= it->by1 + tol) { hit = i; break; }
    }
    text_open(hit, p);
}

static void close_text(void) { TE.open = false; ui.focus = 0; ui_close_popup(); }

static bool apply_text(void) {
    Item *old = text_item_at(TE.item);
    if (TE.item >= 0 && !old) return true;
    if (old && strcmp(TE.value, old->text) == 0 && TE.font == old->text_font &&
        TE.size == old->text_size && TE.color == old->color) return true;
    Item next = {.kind = IT_TEXT, .color = TE.color, .m = old ? old->m : mat_tr(TE.at.x, TE.at.y)};
    if (!text_rebuild(&next, TE.value, TE.font, TE.size)) {
        snprintf(TE.error, sizeof(TE.error), "Enter at least one visible character.");
        return false;
    }
    app_commit();
    Drawing *dr = st_drawing(true);
    int index = TE.item;
    if (old) { item_free(&dr->items[index]); dr->items[index] = next; }
    else { index = (int)arrlen(dr->items); arrput(dr->items, next); }
    doc_touch(app.doc);
    select_item_index_set(index);
    default_size = TE.size;
    default_font = TE.font;
    return true;
}

static int prior(int p) {
    if (!p) return 0;
    do --p; while (p && ((unsigned char)TE.value[p] & 0xc0) == 0x80);
    return p;
}

static int following(int p) {
    const char *s = TE.value + p;
    text_utf8_next(&s);
    return (int)(s - TE.value);
}

static int line_start(int p) { while (p > 0 && TE.value[p-1] != '\n') --p; return p; }
static int line_end(int p) { while (TE.value[p] && TE.value[p] != '\n') ++p; return p; }

static void edit_range(int a, int b, const char *s, int n) {
    int len = (int)strlen(TE.value);
    if (len - (b - a) + n >= TEXT_CAP) return;
    memmove(TE.value + a + n, TE.value + b, len - b + 1);
    if (n) memcpy(TE.value + a, s, n);
    TE.caret = TE.anchor = a + n;
    TE.error[0] = 0;
}

static void edit_char(int cp) {
    char enc[4];
    int n = text_utf8_encode(cp, enc);
    if (n) edit_range(MIN(TE.caret, TE.anchor), MAX(TE.caret, TE.anchor), enc, n);
}

static void clipboard_edit(bool cut) {
    int a = MIN(TE.caret, TE.anchor), b = MAX(TE.caret, TE.anchor);
    if (a == b) return;
    char copy[TEXT_CAP];
    memcpy(copy, TE.value + a, b - a); copy[b - a] = 0;
    sapp_set_clipboard_string(copy);
    if (cut) edit_range(a, b, NULL, 0);
}

static void paste_text(void) {
    const char *s = sapp_get_clipboard_string();
    if (!s || !*s) return;
    char out[TEXT_CAP];
    int a = MIN(TE.caret, TE.anchor), b = MAX(TE.caret, TE.anchor);
    int cap = TEXT_CAP - 1 - ((int)strlen(TE.value) - (b - a)), n = 0;
    int cp;
    while ((cp = text_utf8_next(&s))) {
        if (cp == '\r') { if (*s == '\n') s++; cp = '\n'; }
        if (cp < 32 && cp != '\n' && cp != '\t') continue;
        char enc[4];
        int bytes = text_utf8_encode(cp, enc);
        if (n + bytes > cap) break;
        memcpy(out+n, enc, bytes); n += bytes;
    }
    if (n) edit_range(a, b, out, n);
}

static float partial_width(int a, int b) {
    char line[TEXT_CAP];
    int n = b - a;
    memcpy(line, TE.value + a, n);
    for (int i = 0; i < n; i++) if (line[i] == '\t') line[i] = ' ';
    line[n] = 0;
    return font_width(F_UI, line);
}

static int closest(int a, int b, float x) {
    for (int p = a; p < b;) {
        int q = following(p);
        if (x < (partial_width(a, p) + partial_width(a, q)) / 2) return p;
        p = q;
    }
    return b;
}

static bool key(int k) { return ui.in.key_pressed[k]; }

static void text_input(Rect box) {
    const int row = 24, visible = (int)(box.h - 12) / row;
    UiId id = ui_id("text-content");
    UiResp response = ui_interact(id, box);
    if (response.hover) ui_cursor(SAPP_MOUSECURSOR_IBEAM);
    if (response.pressed || response.held) {
        ui.focus = id;
        int line = TE.top + CLAMP((int)((ui.in.mouse.y - box.y - 6) / row), 0, visible - 1);
        int a = 0;
        for (int q = 0; q < line; q++) { a = line_end(a); if (TE.value[a]) a++; else break; }
        TE.caret = closest(a, line_end(a), ui.in.mouse.x - box.x - 10 + TE.scroll);
        if (response.pressed && !(ui.in.mods & MOD_SHIFT)) TE.anchor = TE.caret;
    }
    if (ui.focus == id) {
        bool ctrl = (ui.in.mods & MOD_CTRL) != 0, shift = (ui.in.mods & MOD_SHIFT) != 0;
        int a = MIN(TE.caret, TE.anchor), b = MAX(TE.caret, TE.anchor);
        if (ctrl && key(SAPP_KEYCODE_A)) { TE.anchor = 0; TE.caret = (int)strlen(TE.value); }
        else if (ctrl && key(SAPP_KEYCODE_C)) clipboard_edit(false);
        else if (ctrl && key(SAPP_KEYCODE_X)) clipboard_edit(true);
        else if (ctrl && key(SAPP_KEYCODE_V)) paste_text();
        else if (key(SAPP_KEYCODE_BACKSPACE)) edit_range(a == b ? prior(a) : a, b, NULL, 0);
        else if (key(SAPP_KEYCODE_DELETE)) edit_range(a, a == b ? following(b) : b, NULL, 0);
        else {
            int p = TE.caret, start = line_start(p), end = line_end(p);
            if (key(SAPP_KEYCODE_LEFT)) p = !shift && a != b ? a : prior(p);
            else if (key(SAPP_KEYCODE_RIGHT)) p = !shift && a != b ? b : following(p);
            else if (key(SAPP_KEYCODE_HOME)) p = ctrl ? 0 : start;
            else if (key(SAPP_KEYCODE_END)) p = ctrl ? (int)strlen(TE.value) : end;
            else if (key(SAPP_KEYCODE_UP) && start > 0) p = closest(line_start(start-1), start-1, partial_width(start, p));
            else if (key(SAPP_KEYCODE_DOWN) && TE.value[end]) p = closest(end+1, line_end(end+1), partial_width(start, p));
            if (p != TE.caret) { TE.caret = p; if (!shift) TE.anchor = p; }
            if (!ctrl && (key(SAPP_KEYCODE_ENTER) || key(SAPP_KEYCODE_KP_ENTER))) edit_char('\n');
            for (int i = 0; i < ui.in.nchars; i++) if (ui.in.chars[i] >= 32 && ui.in.chars[i] != 127) edit_char(ui.in.chars[i]);
        }
        ui.in.nchars = 0;
    }

    int line = 0, total = 0;
    for (int k = 0; TE.value[k]; k++) if (TE.value[k] == '\n') { total++; if (k < TE.caret) line++; }
    TE.top = CLAMP(TE.top, MAX(0, line - visible + 1), line);
    float x = partial_width(line_start(TE.caret), TE.caret);
    TE.scroll = clampf(TE.scroll, MAX(0, x - box.w + 23), x);
    dl_rrect(ui.dl, box, 6, C_S2);
    dl_rrect_border(ui.dl, box, 6, 1, ui.focus == id ? C_AC3 : C_LINE2);
    dl_push_clip(ui.dl, rect_inset(box, 7, 5));
    int a = 0;
    for (int q = 0; q < TE.top; q++) a = line_end(a) + 1;
    for (int q = 0; q < visible && TE.top + q <= total; q++) {
        int b = line_end(a), n = b-a;
        char display[TEXT_CAP];
        memcpy(display, TE.value + a, n); display[n] = 0;
        for (int i = 0; i < n; i++) if (display[i] == '\t') display[i] = ' ';
        float dx = box.x + 10 - TE.scroll, dy = box.y + 6 + q*row;
        int u = MAX(a, MIN(TE.caret, TE.anchor)), v = MIN(b, MAX(TE.caret, TE.anchor));
        if (v > u) dl_rect(ui.dl, rect(dx + partial_width(a,u), dy + 3, partial_width(a,v)-partial_width(a,u), row-6), C_AC3);
        font_draw_in(ui.dl, F_UI, rect(dx, dy, box.w + TE.scroll, row), ALIGN_LEFT, display, C_TX);
        if (TE.top + q == line && ui.focus == id && fmod(ui.time, 1.0) < .68)
            dl_rect(ui.dl, rect(dx + x, dy + 4, 1, row - 8), C_TX);
        a = b + 1;
    }
    dl_pop_clip(ui.dl);
}

void text_window(void) {
    if (!TE.open) return;
    if (app.home || TE.doc != app.doc || !text_layer_ok() || doc_active(app.doc)->id != TE.layer ||
            doc_editing(app.doc) != TE.timeline || doc_tl(app.doc)->frame != TE.frame || app.doc->version != TE.version) { close_text(); return; }
    ui_overlay(true);
    dl_rect(ui.dl, rect(0, 0, ui.w, ui.h), hexa(0x000000, 0x80));
    float bw = MIN(560, ui.w - 24);
    Rect w = rect((ui.w - bw) / 2, MAX(8, (ui.h - 330) / 2), bw, 330);
    dl_shadow(ui.dl, w, 10, 28, hexa(0, 0xb0));
    dl_rrect(ui.dl, w, 10, C_S1);
    dl_rrect_border(ui.dl, w, 10, 1, C_LINE2);
    font_draw_in(ui.dl, F_H2, rect(w.x + 20, w.y + 13, w.w - 40, 30), ALIGN_LEFT, TE.item < 0 ? "Place Text" : "Edit Text", C_TX);

    Rect controls = rect(w.x+20,w.y+219,w.w-40,29);
    Rect sz = rect(controls.x + controls.w * .58f, controls.y, 62, 29);
    char size[16]; snprintf(size, sizeof(size), "%.0f", TE.size);
    if (ui_text_field(ui_id("text-size"), sz, size, sizeof(size), "px")) {
        char *end;
        float px = strtof(size, &end);
        if (end != size && !*end && isfinite(px)) TE.size = roundf(clampf(px, 2, 1024));
        ui.focus = ui_id("text-content");
    }
    Rect color = rect(sz.x + sz.w + 8, controls.y, controls.x + controls.w - sz.x - sz.w - 8, 29);
    if (ui_text_button(ui_id("text-color"), color, "Use Fill", false)) TE.color = col_alpha(app.fill, app.alpha);
    dl_rrect(ui.dl, rect(color.x+4, color.y+8, 12, 12), 3, TE.color);

    const char *msg = TE.error[0] ? TE.error : "Enter: new line    Ctrl+Enter: apply    Esc: cancel";
    font_draw_in(ui.dl, F_SMALL, rect(w.x+20,w.y+250,w.w-40,22), ALIGN_LEFT, msg, C_TX2);
    bool cancel = ui_text_button(ui_id("text-cancel"), rect(w.x+w.w-190,w.y+282,78,32), "Cancel", false);
    bool accept = ui_text_button(ui_id("text-apply"), rect(w.x+w.w-104,w.y+282,84,32), "Apply", true);
    int f = ui_dropdown(ui_id("text-font"), rect(controls.x,controls.y,controls.w*.56f,29),
                        (const char **)TEXT_FONT_NAMES, TEXT_FONT_COUNT, TE.font);
    TE.font = f;
    if (!ui.focus && !ui.popup) ui.focus = ui_id("text-content");
    text_input(rect(w.x + 20, w.y + 53, w.w - 40, 152));
    ui_overlay(false);
    if (cancel || key(SAPP_KEYCODE_ESCAPE)) close_text();
    else if ((accept || ((ui.in.mods & MOD_CTRL) && (key(SAPP_KEYCODE_ENTER) || key(SAPP_KEYCODE_KP_ENTER)))) && apply_text()) close_text();
}
