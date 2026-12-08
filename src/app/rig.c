#include "app/app.h"
#include "geom/geom.h"
#include "sokol/sokol_app.h"

static struct {
    Doc *owner;
    int mode, bone, frame, parent;
    bool add, drag, translate, changed;
    V2 start, end, pivot;
    Mat inv_parent;
    RigKey initial;
} G;

void rig_cancel(void) { G.add = G.drag = false; }

static void sync_doc(Doc *d) {
    if (G.owner != d) {
        G.owner = d;
        app.rig_selected = 0;
        rig_cancel();
    }
    if (app.rig_selected > arrlen(d->bones)) app.rig_selected = 0;
}

static int pick_bone(Doc *d, const RigMatrix *pose, V2 screen) {
    float min = 10.0f;
    int hit = 0;
    for (int i = (int)arrlen(d->bones); i > 0; i--) {
        V2 a = st_screen(mat_ap(pose[i].posed, v2(0, 0)));
        V2 b = st_screen(mat_ap(pose[i].posed, v2(d->bones[i - 1].length, 0)));
        float distance = dist_point_seg(screen, a, b, NULL);
        // Keep the tip of a parent selectable even when it coincides with a child root.
        if (distance + 0.01f < min) { min = distance; hit = i; }
    }
    return hit;
}

void rig_tool(UiResp *re) {
    Doc *d = app.doc;
    sync_doc(d);
    if (d->nedit) { if (re->pressed) app_toast("Rig bones work on the main scene"); return; }
    if (ui.in.key_pressed[SAPP_KEYCODE_ESCAPE] || (G.mode != app.rig_mode && !re->pressed)) rig_cancel();
    if (re->hover || G.add || G.drag) ui_cursor(SAPP_MOUSECURSOR_CROSSHAIR);
    if (re->pressed) {
        rig_cancel();
        if (app.playing) app_play(false);
        G.mode = app.rig_mode;
        G.frame = d->scene.frame;
        G.start = G.end = st_local(ui.press_pos);
        if (G.mode == RIG_ADD) {
            G.add = true;
            G.parent = (ui.in.mods & MOD_SHIFT) ? 0 : app.rig_selected;
        } else {
            RigMatrix pose[RIG_MAX_BONES + 1];
            int frame = G.mode == RIG_POSE ? G.frame : 0;
            rig_evaluate(d, frame, pose);
            app.rig_selected = pick_bone(d, pose, ui.press_pos);
            if (G.mode == RIG_POSE && app.rig_selected && G.frame <= RIG_MAX_KEYS) {
                G.bone = app.rig_selected;
                const RigBone *b = &d->bones[G.bone - 1];
                G.inv_parent = mat_inv(pose[b->parent].posed);
                G.initial = rig_key_at(b, G.frame);
                G.pivot = mat_ap(G.inv_parent, mat_ap(pose[G.bone].posed, v2(0, 0)));
                G.translate = (ui.in.mods & MOD_ALT) != 0;
                G.drag = true;
                G.changed = false;
            }
        }
    }
    if (G.frame != d->scene.frame || (!re->held && !re->released)) { rig_cancel(); return; }
    V2 pointer = re->released && ui.left_release_event ? ui.left_release_pos : ui.in.mouse;
    G.end = st_local(pointer);
    float travel = hypotf(G.end.x - G.start.x, G.end.y - G.start.y);
    if (G.add && re->released) {
        if (travel >= 4 * st_unit() && arrlen(d->bones) < RIG_MAX_BONES) {
            app_commit();
            app.rig_selected = rig_add_bone(d, G.parent, G.start, G.end);
        }
        G.add = false;
    }
    if (G.drag) {
        if (travel >= 2.5f * st_unit() || G.changed) {
            RigKey k = G.initial;
            V2 a = mat_ap(G.inv_parent, G.start), b = mat_ap(G.inv_parent, G.end);
            if (G.translate || hypotf(a.x - G.pivot.x, a.y - G.pivot.y) < 3 * st_unit()) {
                k.offset = v2(k.offset.x + b.x - a.x, k.offset.y + b.y - a.y);
            } else {
                float turn = atan2f(b.y - G.pivot.y, b.x - G.pivot.x) - atan2f(a.y - G.pivot.y, a.x - G.pivot.x);
                k.angle += remainderf(turn, 2 * VX_PI);
                if (ui.in.mods & MOD_SHIFT) k.angle = roundf(k.angle / (VX_PI / 12)) * (VX_PI / 12);
            }
            const RigBone *bone = &d->bones[G.bone - 1];
            RigKey old = rig_key_at(bone, G.frame);
            if (fabsf(k.angle - old.angle) > 0.0001f || hypotf(k.offset.x - old.offset.x, k.offset.y - old.offset.y) > 0.001f) {
                if (!G.changed) app_commit();
                if (rig_put_key(d, G.bone, k)) {
                    d->scene.len = MAX(d->scene.len, G.frame);
                    G.changed = true;
                }
            }
        }
        if (re->released) G.drag = false;
    }
}

static void draw_bone(V2 a, V2 tip, Color c, bool selected) {
    float dx = tip.x - a.x, dy = tip.y - a.y, len = hypotf(dx, dy);
    if (len >= 1) {
        float w = CLAMP(len * 0.11f, 3, 10);
        V2 shoulder = v2(a.x + dx * 0.23f, a.y + dy * 0.23f);
        V2 l = v2(shoulder.x - dy * w / len, shoulder.y + dx * w / len);
        V2 r = v2(shoulder.x + dy * w / len, shoulder.y - dx * w / len);
        dl_tri(ui.dl, a, l, tip, col_a(c, selected ? 185 : 115));
        dl_tri(ui.dl, a, tip, r, col_a(c, selected ? 185 : 115));
        dl_line(ui.dl, l, tip, 1.6f, c);
        dl_line(ui.dl, r, tip, 1.6f, c);
    }
    dl_circle(ui.dl, a, selected ? 4.5f : 3.2f, C_BG);
    dl_circle_border(ui.dl, a, selected ? 4.5f : 3.2f, 1.8f, c);
}

void rig_overlay(void) {
    Doc *d = app.doc;
    sync_doc(d);
    int frame = (app.rig_mode == RIG_POSE || app.playing) ? d->scene.frame : 0;
    RigMatrix pose[RIG_MAX_BONES + 1];
    rig_evaluate(d, frame, pose);
    for (int i = 1; i <= arrlen(d->bones); i++) {
        const RigBone *b = &d->bones[i - 1];
        V2 a = st_screen(mat_ap(pose[i].posed, v2(0, 0)));
        V2 z = st_screen(mat_ap(pose[i].posed, v2(b->length, 0)));
        bool sel = i == app.rig_selected;
        if (sel && b->parent) {
            const RigBone *p = &d->bones[b->parent - 1];
            V2 pt = st_screen(mat_ap(pose[b->parent].posed, v2(p->length, 0)));
            dl_line(ui.dl, pt, a, 1.3f, col_a(hex(0xa6c8ff), 150));
        }
        draw_bone(a, z, sel ? hex(0xf4b675) : hex(0x82c9ea), sel);
        if (sel) {
            dl_rrect(ui.dl, rect(a.x + 8, a.y - 23, font_width(F_SMALL, b->name) + 10, 17), 4, col_a(C_BG, 225));
            font_draw(ui.dl, F_SMALL, a.x + 13, a.y - 11, b->name, C_TX);
        }
    }
    if (G.add) draw_bone(st_screen(G.start), st_screen(G.end), hex(0xa3efb6), true);
}

static bool rig_button(const char *id, const char *label, float x, float y, float w, bool enabled) {
    Rect b = rect(x, y, w, 26);
    if (enabled) return ui_text_button(ui_id(id), b, label, true);
    font_draw_in(ui.dl, F_UI, b, ALIGN_CENTER, label, C_TX3);
    return false;
}
static void rig_caption(Rect r, float y, const char *s, Color c) {
    font_draw_in(ui.dl, F_UI, rect(r.x + 12, y, r.w - 24, 22), ALIGN_LEFT, s, c);
}

void rig_panel(Rect r) {
    Doc *d = app.doc;
    sync_doc(d);
    dl_push_clip(ui.dl, r);
    float x = r.x + 12, y = r.y + 12, w = r.w - 24;
    int sel = app.rig_selected, n = (int)arrlen(d->bones), frame = d->scene.frame;
    char desc[100]; snprintf(desc, sizeof(desc), "Character Rig  /  %d bones", n);
    rig_caption(r, y, desc, C_TX); y += 30;
    RigBone *bone = sel > 0 ? &d->bones[sel - 1] : NULL;
    if (bone) {
        static char name[48];
        UiId name_id = ui_id("rig-name");
        if (ui.focus != name_id) snprintf(name, sizeof(name), "%s", bone->name);
        if (ui_text_field(name_id, rect(x, y, w, 26), name, sizeof(name), NULL) && *name && strcmp(name, bone->name)) {
            app_commit(); snprintf(bone->name, sizeof(bone->name), "%s", name); doc_touch(d);
        }
        y += 32;
        int parent = bone->parent;
        snprintf(desc, sizeof(desc), "Parent: %s", parent ? d->bones[parent - 1].name : "none (root)");
        rig_caption(r, y, desc, C_TX2); y += 24;
        bool leaf = true;
        for (int i = 0; i < n; i++) if (d->bones[i].parent == sel) leaf = false;
        if (rig_button("rig-parent", "Select parent", x, y, (w - 6) / 2, parent != 0)) app.rig_selected = parent;
        if (rig_button("rig-delete", "Delete bone", x + (w + 6) / 2, y, (w - 6) / 2, leaf && app.rig_mode != RIG_POSE)) {
            app_commit(); rig_delete_bone(d, sel); app.rig_selected = parent;
            dl_pop_clip(ui.dl); return;
        }
        y += 36;
    } else {
        rig_caption(r, y, "Add bones: drag from joint to tip.", C_TX2); y += 22;
        rig_caption(r, y, "Shift starts a separate root.", C_TX2); y += 28;
    }

    Layer *l = doc_active(d);
    bool can_bind = l && (doc_drawable(l) || l->type == LT_FOLDER) && !doc_locked(d, l) && app.rig_mode != RIG_POSE;
    if (l) {
        snprintf(desc, sizeof(desc), "Layer: %.40s", l->name);
        rig_caption(r, y, desc, C_TX); y += 22;
        int binding = rig_layer_bone(&d->scene, l, n);
        snprintf(desc, sizeof(desc), "%s: %s", l->rig_bone == 0 ? "Inherited" : "Bound", binding ? d->bones[binding - 1].name : "none");
        rig_caption(r, y, desc, C_TX2); y += 25;
        if (rig_button("rig-bind", "Bind layer", x, y, (w - 6) / 2, can_bind && sel && l->rig_bone != sel)) {
            app_commit(); l->rig_bone = sel; doc_touch(d);
        }
        if (rig_button("rig-unbind", "Unbind", x + (w + 6) / 2, y, (w - 6) / 2, can_bind && binding)) {
            app_commit(); l->rig_bone = -1; doc_touch(d);
        }
        y += 36;
        if (rig_button("rig-inherit", "Inherit from parent layer", x, y, w, can_bind && l->rig_bone != 0)) {
            app_commit(); l->rig_bone = 0; doc_touch(d);
        }
        y += 38;
    }
    if (bone && app.rig_mode == RIG_POSE) {
        bool has = rig_has_key(bone, frame), can_key = frame <= RIG_MAX_KEYS;
        snprintf(desc, sizeof(desc), "Frame %d  /  %s", frame, has ? "pose key" : "no key");
        rig_caption(r, y, desc, C_TX); y += 26;
        if (rig_button("rig-add-key", "Key pose", x, y, (w - 6) / 2, !has && can_key)) {
            app_commit(); rig_put_key(d, sel, rig_key_at(bone, frame)); d->scene.len = MAX(d->scene.len, frame);
        }
        if (rig_button("rig-remove-key", "Remove key", x + (w + 6) / 2, y, (w - 6) / 2, has)) {
            app_commit(); rig_remove_key(d, sel, frame);
        }
        y += 34;
        if (rig_button("rig-reset-key", "Key rest pose", x, y, w, can_key)) {
            app_commit(); rig_put_key(d, sel, (RigKey){.frame = frame}); d->scene.len = MAX(d->scene.len, frame);
        }
    }
    dl_pop_clip(ui.dl);
}
