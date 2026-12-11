// Touch layout for the original editor. Coordinates are dp, not framebuffer pixels.
#include "app/android_workspace.h"
#include "platform/android_input.h"
#include "sokol/sokol_app.h"

static TouchSheet sheet;
bool android_sheet_open(void) { return sheet != SHEET_NONE; }

bool android_button(UiId id, Rect r, IconId icon, bool on) {
    UiResp b = ui_interact(id, r);
    if (on || b.held) dl_rrect(ui.dl, rect_inset(r, 4, 4), 9, on ? C_AC : C_S4);
    icon_draw(ui.dl, icon, v2(r.x + r.w / 2, r.y + r.h / 2), ICON_L,
              icon == IC_SELECT || icon == IC_PLAY, on ? hex(0xffffff) : C_TX);
    return b.clicked;
}

// A vertical swipe takes over from the row under the finger. Use sample
// history to distinguish coalesced quick swipes from taps, too. A horizontal
// start leaves the sequence to sliders and drag-out controls.
bool android_scroll(Rect view, float height, float *offset, float wheel_step, bool allow_hold) {
    static struct {
        const float *owner;
        V2 start;
        float last_y;
        double began;
        bool dragging, yielded;
    } gesture;
    const UiId scroll_id = ui_id("android-scroll");
    Input *in = &ui.in;
    float limit = MAX(0, height - view.h);
    if (ui.popup || (ui.modal && !ui.in_overlay)) {
        if (gesture.owner == offset) gesture.owner = NULL;
        return false;
    }
    if (in->pressed[0]) {
        V2 start = ui.left_press_event ? ui.left_press_pos : in->mouse;
        if (rect_has(view, start)) {
            gesture.owner = offset;
            gesture.start = start;
            gesture.last_y = start.y;
            gesture.began = ui.time;
            gesture.dragging = gesture.yielded = false;
        } else if (gesture.owner == offset) gesture.owner = NULL;
    }
    bool captured = false;
    if (gesture.owner == offset && (in->down[0] || in->released[0])) {
        if (!gesture.dragging && !gesture.yielded) {
            int first = in->pressed[0] && ui.left_press_event ? ui.left_press_sample : 0;
            int last = ui.left_release_event ? ui.left_release_sample : ui.nmsamples;
            for (int i = first; i <= last; i++) {
                V2 p = i < last ? ui.msamples[i] : in->mouse;
                float dx = fabsf(p.x - gesture.start.x), dy = fabsf(p.y - gesture.start.y);
                if (MAX(dx, dy) < 8) continue;
                if (dy >= dx && (!allow_hold || ui.time - gesture.began < .35)) gesture.dragging = true;
                else gesture.yielded = true;
                break;
            }
        }
        if (gesture.dragging) {
            *offset += gesture.last_y - in->mouse.y;
            gesture.last_y = in->mouse.y;
            ui.active = scroll_id; // the lift isn't a click, even over fixed controls
            captured = true;
        }
    }
    if (gesture.owner == offset && !in->down[0]) gesture.owner = NULL;
    if (rect_has(view, in->mouse) && ui_mouse_free()) *offset -= wheel_step * in->wheel_y;
    *offset = CLAMP(*offset, 0, limit);
    return captured;
}

void android_scrollbar(Rect view, float height, float offset) {
    if (height <= view.h || view.h <= 0) return;
    float h = MIN(view.h, MAX(18, view.h * view.h / height));
    float t = offset / (height - view.h);
    dl_rrect(ui.dl, rect(view.x + view.w - 3, view.y + t * (view.h - h), 3, h), 1.5f, C_TX3);
}

static void color_button(Rect r) {
    UiResp b = ui_interact(ui_id("touch-color"), r);
    V2 c = {r.x + r.w / 2, r.y + r.h / 2};
    dl_circle(ui.dl, c, 14, app_color());
    dl_circle_border(ui.dl, c, 14, 1.5f, b.held ? C_AC : C_TX2);
    if (b.clicked) sheet = SHEET_COLOR;
}

static void top_bar(Rect r, bool tablet) {
    dl_rect(ui.dl, r, C_S1);
    dl_rect(ui.dl, rect(r.x, r.y + r.h - 1, r.w, 1), C_LINE);
    float pitch = MIN(48, r.w / (tablet ? 9 : 8));
    if (android_button(ui_id("touch-home"), cut_left(&r, pitch), IC_BACK, false)) {
        text_finish(true);
        app_close_tab(app.tab); // prompt if dirty; closing the last tab opens Home
        return;
    }
    if (android_button(ui_id("touch-save"), cut_left(&r, pitch), IC_SAVE, false)) app_save(false);
    if (android_button(ui_id("touch-export"), cut_left(&r, pitch), IC_EXPORT, false)) vx_android_export_copy();
    if (android_button(ui_id("touch-undo"), cut_left(&r, pitch), IC_UNDO, false)) app_undo();
    if (android_button(ui_id("touch-redo"), cut_left(&r, pitch), IC_REDO, false)) app_redo();
    if (android_button(ui_id("touch-library"), cut_right(&r, pitch), IC_FOLDER, false)) sheet = SHEET_LIBRARY;
    if (tablet) color_button(cut_right(&r, pitch));
    if (android_button(ui_id("touch-options"), cut_right(&r, pitch), IC_SLIDERS, false)) sheet = SHEET_OPTIONS;
    if (android_button(ui_id("touch-settings"), cut_right(&r, pitch), IC_GEAR, false)) {
        text_finish(true);
        settings_open(SET_GENERAL);
    }
    if (r.w > 106) {
        dl_push_clip(ui.dl, r);
        font_draw_in(ui.dl, F_UI_MED, rect_inset(r, 12, 0), ALIGN_LEFT, app.doc->name, C_TX2);
        dl_pop_clip(ui.dl);
    }
}

static void select_touch_tool(char t) {
    if (app.tool != t) text_finish(true);
    app.tool = t;
    if (t == 'B' || t == 'K') app.color_target = 0;
    else if (t == 'Y' || t == 'N') app.color_target = 1;
}

// Reserve the last slots for access to all tools and the current color.
// A tool chosen in the sheet replaces the final shortcut until switched.
static void tool_dock(Rect r, bool vertical, bool tablet) {
    dl_rect(ui.dl, r, C_S1);
    const char *tools = "BEYKVICRNOLQMHAZ";
    float length = vertical ? r.h : r.w;
    int extra = tablet ? 1 : 2;
    int n = CLAMP((int)(length / 44) - extra, 2, (int)strlen(tools));
    float pitch = MIN(50, length / (n + extra));
    const char *selected = strchr(tools, app.tool);
    for (int i = 0; i < n; i++) {
        char t = tools[i];
        if (i == n - 1 && n > 2 && (!selected || selected - tools >= n)) t = app.tool;
        Rect b = vertical ? cut_top(&r, pitch) : cut_left(&r, pitch);
        bool on = app.tool == t;
        if (android_button(ui_idi("touch-tool", t), b, tool_icon(t), on)) {
            if (on) sheet = t == 'B' ? SHEET_BRUSHES : SHEET_OPTIONS;
            else select_touch_tool(t);
        }
    }
    if (!tablet) color_button(vertical ? cut_bottom(&r, pitch) : cut_right(&r, pitch));
    Rect more = vertical ? cut_top(&r, pitch) : cut_left(&r, pitch);
    if (android_button(ui_id("touch-more"), more, IC_GRIP, false)) sheet = SHEET_TOOLS;
}

static void all_tools(Rect r) {
    const char *tools = "BEYKICVAQLNROMHZ";
    float w = r.w / 4, h = r.h / 4;
    for (int i = 0; tools[i]; i++) {
        char t = tools[i];
        Rect b = {r.x + i % 4 * w, r.y + i / 4 * h, w, h};
        bool on = app.tool == t;
        UiResp re = ui_interact(ui_idi("touch-all", t), b);
        if (on || re.held) dl_rrect(ui.dl, rect_inset(b, 3, 3), 8, on ? C_AC2 : C_S3);
        Color color = on ? C_AC : C_TX;
        icon_draw(ui.dl, tool_icon(t), v2(b.x + w / 2, b.y + h / 2 - 8), ICON_L, t == 'V', color);
        const char *label = t == 'Q' ? "Transform" : t == 'A' ? "Points" : t == 'K' ? "Fill" : tool_name(t);
        font_draw_in(ui.dl, F_SMALL, rect(b.x, b.y + h / 2 + 5, w, 18), ALIGN_CENTER, label, color);
        if (re.clicked) { select_touch_tool(t); sheet = SHEET_NONE; }
    }
}

static void drawer(Rect full, bool side) {
    if (!sheet) return;
    if (ui.in.key_pressed[SAPP_KEYCODE_ESCAPE]) {
        if (ui.popup) ui_close_popup(); else sheet = SHEET_NONE;
        return;
    }
    float target_h = sheet == SHEET_TOOLS ? 330 : sheet == SHEET_COLOR ? 438 : 490;
    Rect box = side ? cut_right(&full, MIN(370, full.w)) : cut_bottom(&full, MIN(target_h, full.h));
    if (side && box.h > target_h) box.h = target_h;
    if (!ui.popup && ui.in.pressed[0] && !rect_has(box, ui.left_press_event ? ui.left_press_pos : ui.in.mouse)) {
        sheet = SHEET_NONE;
        return;
    }
    ui_overlay(true);
    ui.modal = true;
    dl_rect(ui.dl, rect(0, 0, ui.w, ui.h), hexa(0x000000, 0x66));
    dl_shadow(ui.dl, box, 10, 18, hexa(0x000000, 0x88));
    dl_rect(ui.dl, box, C_S1);
    Rect head = cut_top(&box, 44);
    dl_rect(ui.dl, rect(head.x, head.y + head.h - 1, head.w, 1), C_LINE);
    const char *titles[] = {"", "Tools", "Color", "Brushes", "Library", "Properties"};
    font_draw_in(ui.dl, F_TITLE, rect_inset(head, 16, 0), ALIGN_LEFT, titles[sheet], C_TX);
    if (android_button(ui_id("touch-done"), cut_right(&head, 48), IC_CHECK, false)) {
        sheet = SHEET_NONE;
        ui_close_popup();
    } else if (sheet == SHEET_TOOLS) all_tools(box);
    else if (sheet == SHEET_COLOR) color_panel(box);
    else android_panel(box, sheet);
    ui_overlay(false);
}

void android_workspace(Rect full) {
    bool tablet = MIN(full.w, full.h) >= 600;
    bool vertical = tablet || full.w > full.h;
    Rect stage = full;
    Rect bar = cut_top(&stage, 48);
    Rect tl = cut_bottom(&stage, android_timeline_height());
    Rect tools = vertical ? cut_right(&stage, 48) : cut_bottom(&stage, 48);
    stage_ui(stage);
    timeline_ui(tl);
    tool_dock(tools, vertical, tablet);
    top_bar(bar, tablet);
    if (!app.home) drawer(full, vertical);
    else sheet = SHEET_NONE;
}
