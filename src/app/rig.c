#include "app/app.h"
#ifdef __ANDROID__
#include "app/android_workspace.h"
#endif
#include "geom/geom.h"
#include "render/scene.h"
#include "sokol/sokol_app.h"

static struct {
    Doc *owner;
    int mode, bone, frame, parent;
    bool add, drag, translate, changed, tip, target_drag;
    RigTargetKey target;
    RigIK ik;
    float scroll, content;
    V2 start, end, pivot;
    Mat inv_parent;
    RigKey initial;
} G;

static struct {
    Doc *owner;
    int frame, layer, node;
    bool drag, changed, create;
    V2 start, end;
    Mat inv;
    WarpKey initial;
    bool corrective_tab;
    float edit_weight;
    WarpCorrective corrective_initial;
} W;

static void warp_gesture(UiResp *re);
static void warp_overlay(void);
static void warp_panel(Rect r);

void rig_cancel(void) { G.add = G.drag = G.target_drag = W.drag = W.create = false; }

static void sync_doc(Doc *d) {
    if (G.owner != d) {
        G.owner = d;
        G.scroll = G.content = 0;
        W.corrective_tab = false;
        app.rig_selected = 0;
        rig_cancel();
    }
    if (app.rig_selected > arrlen(d->bones)) app.rig_selected = 0;
}

static bool pose_mode(int mode) { return mode == RIG_POSE || mode == RIG_IK; }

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

static int pick_target(Doc *d, int frame, V2 screen) {
    float min = 10;
    int hit = 0;
    for (int i = 1; i <= arrlen(d->bones); i++) {
        RigTargetKey t = rig_target_at(&d->bones[i - 1], frame);
        if (!t.enabled) continue;
        V2 at = st_screen(t.position);
        float dist = hypotf(at.x - screen.x, at.y - screen.y);
        if (dist < min) { min = dist; hit = i; }
    }
    return hit;
}

static RigTargetKey target_at_tip(Doc *d, int lower, int frame) {
    RigMatrix pose[RIG_MAX_BONES + 1];
    rig_evaluate(d, frame, pose);
    const RigBone *b = &d->bones[lower - 1];
    Mat lo = pose[lower].posed, up = pose[b->parent].posed;
    float cross = (lo.tx - up.tx) * lo.b - (lo.ty - up.ty) * lo.a;
    return (RigTargetKey){.frame=frame, .position=mat_ap(lo, v2(b->length, 0)),
                          .enabled=true, .flip=cross < -1e-5f};
}

static bool target_owns_bone(Doc *d, int bone, int frame) {
    for (int i = 1; i <= arrlen(d->bones); i++) {
        const RigBone *b = &d->bones[i - 1];
        if ((i == bone || b->parent == bone) && rig_target_at(b, frame).enabled) return true;
    }
    return false;
}

void rig_tool(UiResp *re) {
    Doc *d = app.doc;
    sync_doc(d);
    if (d->nedit) { if (re->pressed) app_toast("Rig tools work on the main scene"); return; }
    if (app.rig_mode == RIG_WARP) { G.drag = G.add = false; warp_gesture(re); return; }
    W.drag = W.create = false;
    if (ui.in.key_pressed[SAPP_KEYCODE_ESCAPE] || (G.mode != app.rig_mode && !re->pressed)) rig_cancel();
    if (re->hover || G.add || G.drag || G.target_drag) ui_cursor(SAPP_MOUSECURSOR_CROSSHAIR);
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
            int frame = pose_mode(G.mode) ? G.frame : 0;
            rig_evaluate(d, frame, pose);
            int hit = G.mode == RIG_IK ? pick_target(d, frame, ui.press_pos) : 0;
            if (!hit) hit = pick_bone(d, pose, ui.press_pos);
            // At a shared joint the selected bone's handle wins.
            if (G.mode == RIG_SELECT && app.rig_selected) {
                int b = app.rig_selected;
                V2 base = st_screen(mat_ap(pose[b].rest, v2(0, 0)));
                V2 tip = st_screen(mat_ap(pose[b].rest, v2(d->bones[b-1].length, 0)));
                if (hypotf(base.x - ui.press_pos.x, base.y - ui.press_pos.y) <= 7 ||
                    hypotf(tip.x - ui.press_pos.x, tip.y - ui.press_pos.y) <= 7) hit = b;
            }
            app.rig_selected = hit;
            G.changed = false;
            if (G.mode == RIG_SELECT && hit) {
                V2 a = mat_ap(pose[hit].rest, v2(0, 0));
                V2 b = mat_ap(pose[hit].rest, v2(d->bones[hit-1].length, 0));
                float da = hypotf(a.x - G.start.x, a.y - G.start.y);
                float db = hypotf(b.x - G.start.x, b.y - G.start.y);
                G.tip = db < da;
                G.pivot = G.tip ? b : a;
                G.bone = hit;
                G.drag = MIN(da, db) <= 8 * st_unit();
            } else if (G.mode == RIG_IK && hit && G.frame <= RIG_MAX_KEYS) {
                G.bone = hit;
                G.target = rig_target_at(&d->bones[hit - 1], G.frame);
                if (G.target.enabled) G.target_drag = true;
                else if (rig_ik_init(d, hit, G.frame, &G.ik)) {
                    if (target_owns_bone(d, hit, G.frame) || target_owns_bone(d, G.ik.upper, G.frame))
                        app_toast("Release the overlapping IK target before posing this chain");
                    else {
                        G.pivot = mat_ap(pose[hit].posed, v2(d->bones[hit-1].length, 0));
                        G.drag = true;
                    }
                }
            } else if (G.mode == RIG_POSE && hit && G.frame <= RIG_MAX_KEYS) {
                G.bone = app.rig_selected;
                const RigBone *b = &d->bones[G.bone - 1];
                G.inv_parent = mat_inv(pose[b->parent].posed);
                G.initial = rig_key_at(b, G.frame);
                G.pivot = mat_ap(G.inv_parent, mat_ap(pose[G.bone].posed, v2(0, 0)));
                G.translate = (ui.in.mods & MOD_ALT) != 0;
                G.drag = G.translate || !target_owns_bone(d, hit, G.frame);
                if (!G.drag) app_toast("IK target controls rotation. Alt-drag to translate.");
                G.changed = false;
            }
        }
    }
    if (G.frame != d->scene.frame || (!re->held && !re->released)) { rig_cancel(); return; }
    V2 pointer = re->released && ui.left_release_event ? ui.left_release_pos : ui.in.mouse;
    G.end = st_local(pointer);
    float travel = hypotf(G.end.x - G.start.x, G.end.y - G.start.y);
    if (G.target_drag) {
        RigTargetKey k = G.target;
        k.position = v2(clampf(k.position.x + G.end.x - G.start.x, -1e6f, 1e6f),
                        clampf(k.position.y + G.end.y - G.start.y, -1e6f, 1e6f));
        k.flip ^= (ui.in.mods & MOD_SHIFT) != 0;
        if (travel >= 2.5f * st_unit() || G.changed) {
            RigTargetKey old = rig_target_at(&d->bones[G.bone - 1], G.frame);
            if (old.flip != k.flip || fabsf(old.position.x - k.position.x) + fabsf(old.position.y - k.position.y) > 1e-4f) {
                if (!G.changed) app_commit();
                if (rig_target_put(d, G.bone, k)) {
                    G.changed = true;
                    d->scene.len = MAX(d->scene.len, G.frame);
                }
            }
        }
        if (re->released) G.target_drag = false;
        return;
    }
    if (G.add && re->released) {
        if (travel >= 4 * st_unit() && arrlen(d->bones) < RIG_MAX_BONES) {
            app_commit();
            app.rig_selected = rig_add_bone(d, G.parent, G.start, G.end);
        }
        G.add = false;
    }
    if (G.drag && G.mode != RIG_POSE) {
        if (travel >= 2.5f * st_unit() || G.changed) {
            V2 at = v2(G.pivot.x + G.end.x - G.start.x, G.pivot.y + G.end.y - G.start.y);
            if (G.mode == RIG_IK) {
                RigKey a, b;
                if (rig_ik_solve(&G.ik, at, (ui.in.mods & MOD_SHIFT) != 0, &a, &b)) {
                    if (!G.changed) app_commit();
                    rig_put_key(d, G.ik.upper, a);
                    rig_put_key(d, G.ik.lower, b);
                    d->scene.len = MAX(d->scene.len, G.frame);
                    G.changed = true;
                }
            } else {
                if (!G.changed) app_commit();
                rig_adjust_rest(d, G.bone, at, G.tip);
                G.changed = true;
            }
        }
        if (re->released) G.drag = false;
    } else if (G.drag) {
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
    if (app.rig_mode == RIG_WARP) { warp_overlay(); return; }
    int frame = (pose_mode(app.rig_mode) || app.playing) ? d->scene.frame : 0;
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
            if (app.rig_mode == RIG_SELECT) {
                dl_circle(ui.dl, z, 4.5f, C_BG);
                dl_circle_border(ui.dl, z, 4.5f, 1.8f, hex(0xf4b675));
            }
            dl_rrect(ui.dl, rect(a.x + 8, a.y - 23, font_width(F_SMALL, b->name) + 10, 17), 4, col_a(C_BG, 225));
            font_draw(ui.dl, F_SMALL, a.x + 13, a.y - 11, b->name, C_TX);
        }
    }
    if (app.rig_mode == RIG_IK) for (int i = 1; i <= arrlen(d->bones); i++) {
        const RigBone *b = &d->bones[i - 1];
        RigTargetKey t = rig_target_at(b, frame);
        if (!t.enabled) continue;
        V2 pin = st_screen(t.position), tip = st_screen(mat_ap(pose[i].posed, v2(b->length, 0)));
        Color c = i == app.rig_selected ? hex(0xf4d1ff) : hex(0xc18eff);
        if (hypotf(tip.x - pin.x, tip.y - pin.y) > 4)
            dl_line(ui.dl, tip, pin, 1.5f, col_a(c, 140));
        V2 top=v2(pin.x,pin.y-8), left=v2(pin.x-8,pin.y), right=v2(pin.x+8,pin.y), low=v2(pin.x,pin.y+8);
        dl_tri(ui.dl, top, right, low, c);
        dl_tri(ui.dl, top, low, left, c);
        dl_circle(ui.dl, pin, 2, C_BG);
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
    if (app.rig_mode == RIG_WARP) { warp_panel(r); return; }
    V2 mouse = ui.in.mouse;
#ifdef __ANDROID__
    android_scroll(r, G.content, &G.scroll, 35, false);
#else
    if (rect_has(r, mouse) && ui_mouse_free() && ui.in.wheel_y) G.scroll -= ui.in.wheel_y * 35;
#endif
    G.scroll = clampf(G.scroll, 0, MAX(0, G.content - r.h));
    if (!ui.popup && !rect_has(r, mouse)) ui.in.mouse = v2(-1e6f, -1e6f);
    dl_push_clip(ui.dl, r);
    float x = r.x + 12, y = r.y + 12 - G.scroll, w = r.w - 24;
    int sel = app.rig_selected, n = (int)arrlen(d->bones), frame = d->scene.frame;
    char desc[100]; snprintf(desc, sizeof(desc), "Character Rig  /  %d bones", n);
    rig_caption(r, y, desc, C_TX); y += 30;
    RigBone *bone = sel > 0 ? &d->bones[sel - 1] : NULL;
    if (app.rig_mode == RIG_IK) {
        rig_caption(r, y, "Scene-space IK target", C_TX); y += 24;
        bool can = !app.playing && frame <= RIG_MAX_KEYS && rig_target_can_bind(d, sel);
        RigTargetKey k = rig_target_at(bone, frame);
        if (k.enabled) {
            if (rig_button("ik-hold-target", "Key held position", x, y, w, can && !rig_target_has_key(bone, frame))) {
                app_commit(); rig_target_put(d, sel, k); d->scene.len = MAX(d->scene.len, frame);
            }
            y += 31;
            if (rig_button("ik-match-release", "Match pose and release", x, y, w, can)) {
                app_commit(); rig_target_release(d, sel, frame, true);
                d->scene.len = MAX(d->scene.len, frame);
            }
            y += 31;
            if (rig_button("ik-release-target", "Release to authored FK", x, y, w, can)) {
                app_commit(); rig_target_release(d, sel, frame, false);
                d->scene.len = MAX(d->scene.len, frame);
            }
            y += 31;
            if (rig_button("ik-flip-target", "Flip bend", x, y, w, can)) {
                app_commit(); k.flip = !k.flip; rig_target_put(d, sel, k);
                d->scene.len = MAX(d->scene.len, frame);
            }
            y += 31;
            rig_caption(r, y, "Drag the purple diamond to move.", C_TX2); y += 23;
        } else {
            RigIK probe;
            bool valid_chain = can && rig_ik_init(d, sel, frame, &probe);
            if (rig_button("ik-pin-target", "Pin current tip", x, y, w, valid_chain)) {
                app_commit(); rig_target_put(d, sel, target_at_tip(d, sel, frame));
                d->scene.len = MAX(d->scene.len, frame);
            }
            y += 31;
            if (!valid_chain) { rig_caption(r, y, "Select an available lower bone.", C_TX2); y += 23; }
        }
        if (rig_button("ik-remove-target", "Remove target key", x, y, w,
                       !app.playing && rig_target_has_key(bone, frame))) {
            app_commit(); rig_target_remove(d, sel, frame);
        }
        y += 36;
    }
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
        if (rig_button("rig-delete", "Delete bone", x + (w + 6) / 2, y, (w - 6) / 2, leaf && !pose_mode(app.rig_mode))) {
            app_commit(); rig_delete_bone(d, sel); app.rig_selected = parent;
            dl_pop_clip(ui.dl); ui.in.mouse = mouse; return;
        }
        y += 36;
        if (!pose_mode(app.rig_mode)) {
            UiId id = ui_id("rig-reparent");
            Rect anchor = rect(x, y, w, 26);
            static int page;
            bool keyed = false;
            for (int i = 0; i < n; i++) if (arrlen(d->bones[i].keys) || arrlen(d->bones[i].targets)) keyed = true;
            if (!keyed && rig_button("rig-reparent", "Change parent", x, y, w, true)) {
                page = 0;
                ui_open_popup(id, anchor);
            }
            if (keyed) rig_caption(r, y, "Reparent before adding pose keys", C_TX3);
            int chosen = -1;
            if (!keyed && ui_popup_begin(id, rect(x, y + 29, MAX(w, 200), 264))) {
                int pages = n / 8 + 1;
                Rect row = ui_menu_row(28);
                if (ui_text_button(ui_id("rig-parent-prev"), rect(row.x, row.y, 52, 24), "<", page > 0) && page > 0) page--;
                if (ui_text_button(ui_id("rig-parent-next"), rect(row.x + row.w - 52, row.y, 52, 24), ">", page + 1 < pages) && page + 1 < pages) page++;
                for (int i = page * 8; i <= n && i < page * 8 + 8; i++) {
                    if (i) snprintf(desc, sizeof(desc), "%d / %s", i, d->bones[i-1].name);
                    else snprintf(desc, sizeof(desc), "No parent (root)");
                    if (ui_menu_item(desc, NULL, rig_can_reparent(d, sel, i), i == parent)) chosen = i;
                }
                ui_popup_end();
            }
            if (chosen >= 0) {
                app_commit();
                app.rig_selected = rig_reparent(d, sel, chosen);
                dl_pop_clip(ui.dl); ui.in.mouse = mouse; return;
            }
            y += 34;
        }
    } else {
        rig_caption(r, y, "Add bones: drag from joint to tip.", C_TX2); y += 22;
        rig_caption(r, y, "Shift starts a separate root.", C_TX2); y += 28;
    }

    Layer *l = doc_active(d);
    bool can_bind = l && (doc_drawable(l) || l->type == LT_FOLDER) && !doc_locked(d, l) && !pose_mode(app.rig_mode);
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
    if (bone && pose_mode(app.rig_mode)) {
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
    if (n && pose_mode(app.rig_mode)) {
        y += 35;
        bool can_key_all = frame <= RIG_MAX_KEYS;
        if (rig_button("rig-key-all", "Key whole pose", x, y, w, can_key_all)) {
            app_commit();
            for (int i = 1; i <= n; i++) rig_put_key(d, i, rig_key_at(&d->bones[i-1], frame));
            d->scene.len = MAX(d->scene.len, frame);
        }
        y += 34;
        if (rig_button("rig-rest-all", "Key whole rest pose", x, y, w, can_key_all)) {
            app_commit();
            for (int i = 1; i <= n; i++) rig_put_key(d, i, (RigKey){.frame=frame});
            d->scene.len = MAX(d->scene.len, frame);
        }
        y += 34;
    }
    G.content = y - r.y + G.scroll + 12;
    dl_pop_clip(ui.dl);
    ui.in.mouse = mouse;
}


/* Warp tools work in the layer's rig space; handles follow its bone pose. */
static Mat warp_layer_pose(Doc *d, Layer *l, const RigMatrix *pose) {
    int b = rig_layer_bone(&d->scene,l,(int)arrlen(d->bones));
    return pose[b].delta;
}
static V2 warp_ui_point(const Warp *w, const WarpKey *k, Mat bone, V2 p) {
    return st_screen(mat_ap(bone,warp_point(w,k,p)));
}
static void warp_gesture(UiResp *re) {
    Doc *d=app.doc;
    Layer *l=doc_active(d);
    Warp *w=l ? warp_find(d,l->id) : NULL;
    if (!l || st_cannot_edit() || ui.in.key_pressed[SAPP_KEYCODE_ESCAPE] || app.playing) {
        W.drag=W.create=false; return;
    }
    if (re->hover || W.drag || W.create) ui_cursor(SAPP_MOUSECURSOR_CROSSHAIR);
    if (!w) {
        if (re->pressed && arrlen(d->warps)<WARP_MAX_LAYERS) {
            W.owner=d; W.layer=l->id; W.frame=d->scene.frame; W.drag=false; W.create=true;
            RigMatrix pose[RIG_MAX_BONES+1];
            rig_evaluate(d,d->scene.frame,pose);
            W.inv=mat_inv(warp_layer_pose(d,l,pose));
            W.start=W.end=mat_ap(W.inv,st_local(ui.press_pos));
        }
        if (!W.create || W.owner!=d || W.layer!=l->id || W.frame!=d->scene.frame ||
            (!re->held && !re->released)) { W.create=false; return; }
        W.end=mat_ap(W.inv,st_local(re->released && ui.left_release_event ? ui.left_release_pos : ui.in.mouse));
        if (re->released) {
            float ww=fabsf(W.start.x-W.end.x), hh=fabsf(W.start.y-W.end.y);
            if (ww>=MAX(1,5*st_unit()) && hh>=MAX(1,5*st_unit())) {
                app_commit();
                warp_add(d,l->id,rect(MIN(W.start.x,W.end.x),MIN(W.start.y,W.end.y),ww,hh));
            }
            W.create=false;
        }
        return;
    }
    W.create=false;
    if (re->pressed) {
        W.drag = false;
        int f=d->scene.frame, hit=-1;
        if (!W.corrective_tab && (f > RIG_MAX_KEYS || (!warp_has_key(w,f) && arrlen(w->keys) >= WARP_MAX_KEYS))) return;
        RigMatrix pose[RIG_MAX_BONES+1];
        rig_evaluate(d,f,pose);
        float weight = warp_corrective_weight(d,w,pose);
        if (W.corrective_tab && weight < .2f) return;
        WarpKey k=warp_evaluate(d,w,f,pose);
        Mat bone=warp_layer_pose(d,l,pose);
        float dist=10;
        for (int i=0;i<WARP_POINTS;i++) {
            V2 p=warp_ui_point(w,&k,bone,warp_node(w,i));
            float dd=hypotf(p.x-ui.press_pos.x,p.y-ui.press_pos.y);
            if (dd < dist) { hit=i; dist=dd; }
        }
        if (hit >= 0) {
            Mat inv=mat_inv(bone);
            W.owner=d; W.layer=l->id; W.frame=f; W.node=hit; W.inv=inv;
            W.start=mat_ap(inv,st_local(ui.press_pos)); W.initial=warp_at(w,f);
            W.corrective_initial=w->corrective; W.edit_weight=W.corrective_tab ? weight : 0;
            W.changed=false; W.drag=true;
        }
    }
    if (!W.drag || W.owner != d || W.layer != l->id || W.frame != d->scene.frame ||
        (!re->held && !re->released)) { W.drag=false; return; }
    V2 p=mat_ap(W.inv,st_local(re->released && ui.left_release_event ? ui.left_release_pos : ui.in.mouse));
    float dx=p.x-W.start.x, dy=p.y-W.start.y;
    if (ui.in.mods & MOD_SHIFT) { if (fabsf(dx) > fabsf(dy)) dy=0; else dx=0; }
    if (hypotf(dx,dy) > 2.5f * st_unit() || W.changed) {
        if (W.edit_weight > 0) {
            WarpCorrective c=W.corrective_initial;
            V2 at=c.offset[W.node], old=w->corrective.offset[W.node];
            c.offset[W.node]=v2(CLAMP(at.x+dx/W.edit_weight,-1e6f,1e6f),
                               CLAMP(at.y+dy/W.edit_weight,-1e6f,1e6f));
            V2 now=c.offset[W.node];
            if (fabsf(old.x-now.x)+fabsf(old.y-now.y) > 1e-4f) {
                if (!W.changed) app_commit();
                if (warp_set_corrective(d,w,c)) W.changed=true;
            }
        } else {
            WarpKey k=W.initial, old=warp_at(w,W.frame);
            V2 at=k.offset[W.node];
            k.offset[W.node]=v2(CLAMP(at.x+dx,-1e6f,1e6f),CLAMP(at.y+dy,-1e6f,1e6f));
            V2 before=old.offset[W.node], now=k.offset[W.node];
            if (fabsf(before.x-now.x)+fabsf(before.y-now.y) > 1e-4f) {
                if (!W.changed) app_commit();
                if (warp_put_key(d,w,k)) { W.changed=true; d->scene.len=MAX(d->scene.len,W.frame); }
            }
        }
    }
    if (re->released) W.drag=false;
}
static void warp_overlay(void) {
    Doc *d=app.doc;
    Layer *l=doc_active(d);
    const Warp *w=l ? warp_find(d,l->id) : NULL;
    if (!l || app.playing || doc_hidden(d,l)) return;
    RigMatrix pose[RIG_MAX_BONES+1];
    rig_evaluate(d,d->scene.frame,pose);
    if (!w && W.create && W.owner==d && W.layer==l->id) {
        Warp preview={.box=rect(MIN(W.start.x,W.end.x),MIN(W.start.y,W.end.y),
                                fabsf(W.start.x-W.end.x),fabsf(W.start.y-W.end.y))};
        Mat m=warp_layer_pose(d,l,pose);
        const int corners[]={0,2,8,6,0};
        for (int i=0;i<4;i++)
            dl_line(ui.dl,st_screen(mat_ap(m,warp_node(&preview,corners[i]))),
                     st_screen(mat_ap(m,warp_node(&preview,corners[i+1]))),1.25f,hex(0x71ddc7));
        return;
    }
    if (!w) return;
    WarpKey k=warp_evaluate(d,w,d->scene.frame,pose);
    Mat bone=warp_layer_pose(d,l,pose);
    Color c=W.corrective_tab ? hex(0xf3a9ed) : hex(0x71ddc7);
    for (int j=0;j<WARP_SIDE;j++) for (int i=1;i<=24;i++) {
        float a=(i-1)/24.f, b=i/24.f;
        float xx=w->box.x+w->box.w*j*.5f, yy=w->box.y+w->box.h*j*.5f;
        V2 p=v2(w->box.x+w->box.w*a,yy), q=v2(w->box.x+w->box.w*b,yy);
        dl_line(ui.dl,warp_ui_point(w,&k,bone,p),warp_ui_point(w,&k,bone,q),1.25f,c);
        p=v2(xx,w->box.y+w->box.h*a); q=v2(xx,w->box.y+w->box.h*b);
        dl_line(ui.dl,warp_ui_point(w,&k,bone,p),warp_ui_point(w,&k,bone,q),1.25f,c);
    }
    for (int i=0;i<WARP_POINTS;i++) {
        V2 p=warp_ui_point(w,&k,bone,warp_node(w,i));
        dl_circle(ui.dl,p,4.7f,C_BG);
        dl_circle_border(ui.dl,p,4.7f,1.5f,W.drag && W.node==i ? hex(0xffe6a1) : c);
    }
}
static void warp_panel(Rect r) {
    Doc *d=app.doc;
    Layer *l=doc_active(d);
    Warp *w=l ? warp_find(d,l->id) : NULL;
    int frame=d->scene.frame;
    float scroll = 0;
#ifdef __ANDROID__
    static float warp_scroll, content;
    android_scroll(r, content, &warp_scroll, 35, false);
    scroll = warp_scroll;
#endif
    float x=r.x+12, y=r.y+12-scroll, width=r.w-24;
    V2 mouse=ui.in.mouse;
    if (!rect_has(r,mouse)) ui.in.mouse=v2(-1e6f,-1e6f);
    dl_push_clip(ui.dl,r);
    rig_caption(r,y,"Warp Deformer",C_TX); y+=28;
    char buf[86];
    snprintf(buf,sizeof(buf),"Layer: %s",l ? l->name : "none");
    rig_caption(r,y,buf,C_TX2); y+=28;
    bool enabled=!app.playing && !st_cannot_edit();
    if (!w) {
        float b[]={1e30f,1e30f,-1e30f,-1e30f};
        if (rig_button("warp-add","Fit grid to artwork",x,y,width,
                enabled && arrlen(d->warps)<WARP_MAX_LAYERS && l && layer_frame_bounds(d,l,frame,mat_id(),b,0))) {
            float px=MAX(4.f,(b[2]-b[0])*.06f),py=MAX(4.f,(b[3]-b[1])*.06f);
            app_commit();
            warp_add(d,l->id,rect(b[0]-px,b[1]-py,b[2]-b[0]+px*2,b[3]-b[1]+py*2));
        }
        y+=34; rig_caption(r,y,"Or drag a rectangle on the stage.",C_TX3);
    } else {
        if (rig_button("warp-tab",W.corrective_tab ? "Editing: Bone correction" : "Editing: Timeline shape",
                       x,y,width,true)) { W.corrective_tab=!W.corrective_tab; W.drag=false; }
        y+=34;
        if (W.corrective_tab) {
            int driver=w->corrective.driver;
            int candidate=driver ? driver : app.rig_selected;
            RigMatrix pose[RIG_MAX_BONES+1];
            rig_evaluate(d,frame,pose);
            float angle=rig_pose_angle(d,candidate,pose);
            float weight=warp_corrective_weight(d,w,pose);
            snprintf(buf,sizeof(buf),"%s: %.38s",driver ? "Driver" : "Selected bone",
                     candidate ? d->bones[candidate-1].name : "none");
            rig_caption(r,y,buf,C_TX2); y+=24;
            snprintf(buf,sizeof(buf),"Bend %+.0f deg   /   %.0f%%",angle*(180/VX_PI),100*weight);
            rig_caption(r,y,buf,C_TX2); y+=23;
            if (driver) {
                snprintf(buf,sizeof(buf),"Captured at %+.0f deg",w->corrective.angle*(180/VX_PI));
                rig_caption(r,y,buf,C_TX3); y+=22;
            }
            if (rig_button("warp-capture-angle",driver ? "Update captured angle" : "Capture selected bone angle",
                           x,y,width,enabled && candidate && fabsf(angle) >= 5*VX_PI/180)) {
                app_commit();
                WarpCorrective c=w->corrective; c.driver=candidate; c.angle=angle;
                warp_set_corrective(d,w,c); W.drag=false;
            }
            y+=35;
            if (driver && rig_button("warp-remove-corrective","Remove bone correction",x,y,width,enabled)) {
                app_commit(); warp_set_corrective(d,w,(WarpCorrective){0}); W.drag=false;
            }
            if (driver) y+=34;
            rig_caption(r,y,!candidate ? "Select a bone in Pose first." :
                !driver ? "Scrub to a bent pose, then capture." :
                weight < .2f ? "Bend toward the captured angle to edit." : "Drag pink handles to shape the bend.",C_TX3);
        } else {
            bool has=warp_has_key(w,frame);
            bool can_key=enabled && frame<=RIG_MAX_KEYS && (has || arrlen(w->keys)<WARP_MAX_KEYS);
            snprintf(buf,sizeof(buf),"Frame %d  /  %s",frame,has ? "warp key" : "no warp key");
            rig_caption(r,y,buf,C_TX2); y+=28;
            if (rig_button("warp-key","Key current shape",x,y,width,can_key && !has)) {
                app_commit(); warp_put_key(d,w,warp_at(w,frame)); d->scene.len=MAX(d->scene.len,frame);
            }
            y+=32;
            if (rig_button("warp-key-rest","Key neutral shape",x,y,width,can_key)) {
                app_commit(); warp_put_key(d,w,(WarpKey){.frame=frame}); d->scene.len=MAX(d->scene.len,frame);
            }
            y+=32;
            if (rig_button("warp-remove-key","Remove this key",x,y,width,enabled && has)) {
                app_commit(); warp_delete_key(d,w,frame);
            }
            y+=39;
            if (rig_button("warp-remove","Remove grid and its keys",x,y,width,enabled)) {
                app_commit(); warp_delete(d,l->id);
            }
            y+=36;
            rig_caption(r,y,"Shift locks the drag to one axis.",C_TX3);
        }
    }
#ifdef __ANDROID__
    content = y + scroll - r.y + 32;
    android_scrollbar(r, content, scroll);
#endif
    dl_pop_clip(ui.dl); ui.in.mouse=mouse;
}
