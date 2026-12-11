// Stage point text. The visible draft is a viewport-only drawing; the
// document and exporters continue to see the last committed version.
#include "app/app.h"
#include "doc/text.h"
#include "assets.h"
#include "stb/stb_truetype.h"
#include "sokol/sokol_app.h"

typedef struct {
    char value[TEXT_CAP];
    int caret, anchor;
} TextEditStep;
#define TEXT_EDIT_HISTORY 48
static struct {
    Doc *doc;
    int timeline, layer, frame, item;
    u32 version;
    Mat matrix;
    float size;
    int font;
    Color color;
    bool open, dirty, dragging;
    char value[TEXT_CAP];
    int caret, anchor, row[TEXT_CAP], lines;
    float x[TEXT_CAP], width, line_h;
    Rect props, palette;
    Item draft;
    Drawing preview;
    TextEditStep steps[TEXT_EDIT_HISTORY];
    int num_steps, step;
} TE;
static float default_size = 48;
static int default_font;

bool text_editing(void) { return TE.open; }

static bool text_layer_ok(void) {
    Layer *l = doc_active(app.doc);
    return l && !doc_hidden(app.doc,l) && (l->type == LT_VECTOR || l->type == LT_MASK || l->type == LT_GUIDE) && !st_cannot_edit();
}

static Item *text_item_at(int i) {
    Drawing *dr = st_drawing(false);
    return dr && i >= 0 && i < arrlen(dr->items) && dr->items[i].kind == IT_TEXT ? &dr->items[i] : NULL;
}

static bool valid(void) {
    return TE.open && !app.home && app.doc && TE.doc == app.doc && text_layer_ok() &&
        doc_active(app.doc)->id == TE.layer && doc_editing(app.doc) == TE.timeline &&
        doc_tl(app.doc)->frame == TE.frame && app.doc->version == TE.version;
}

static void close_text(void) {
    if (!TE.open) return;
    TE.open = false;
    if (ui.focus == ui_id("stage-text")) ui.focus = 0;
    item_free(&TE.draft);
    arrfree(TE.preview.items);
    st_invalidate();
}

void text_open(int index, V2 at) {
    if (TE.open) text_finish(true);
    if (!text_layer_ok()) { app_toast("%s", st_cannot_edit() ? st_cannot_edit() : "Text needs an editable vector, mask or guide layer"); return; }
    Item *it = text_item_at(index);
    if (index >= 0 && !it) return;
    if (app.playing) app_play(false);
    memset(&TE, 0, sizeof(TE));
    TE.open = TE.dirty = true; TE.doc = app.doc; TE.layer = doc_active(app.doc)->id;
    TE.timeline = doc_editing(app.doc); TE.frame = doc_tl(app.doc)->frame; TE.version = app.doc->version;
    TE.item = index; TE.matrix = it ? it->m : mat_tr(at.x,at.y);
    TE.size = it ? it->text_size : default_size;
    TE.font = it ? it->text_font : default_font;
    TE.color = it ? it->color : col_alpha(app.fill, app.alpha);
    if (it && it->text) snprintf(TE.value, sizeof(TE.value), "%s", it->text);
    TE.caret = TE.anchor = (int)strlen(TE.value);
    ui.focus = ui_id("stage-text"); ui.in.nchars = 0;
    ui_close_popup(); app.right_tab = 2; app.color_target=0; st_invalidate();
}

void text_finish(bool commit) {
    if (!valid() || !commit) { close_text(); return; }
    Item *old = text_item_at(TE.item);
    const bool replacing = old != NULL;
    if ((TE.item >= 0 && !old) ||
        (old && strcmp(TE.value, old->text) == 0 && TE.font == old->text_font &&
         TE.size == old->text_size && TE.color == old->color)) { close_text(); return; }
    Item next = old ? item_copy(old) : (Item){.kind=IT_TEXT,.m=TE.matrix,.alpha=1};
    next.color = TE.color;
    bool painted = text_rebuild(&next,TE.value,TE.font,TE.size);
    if (!painted) item_free(&next);
    if (!painted && (!replacing || strspn(TE.value," \n\r\t") != strlen(TE.value))) { close_text(); return; }
    default_size=TE.size;default_font=TE.font;
    int index=TE.item;
    app_commit();
    Drawing *dr=st_drawing(true);
    if(replacing) {
        item_free(&dr->items[index]);
        if(painted) dr->items[index]=next;
        else {arrdel(dr->items,index);index=-1;}
    } else {index=(int)arrlen(dr->items);arrput(dr->items,next);}
    doc_touch(app.doc);
    close_text();
    if(index>=0) select_item_index_set(index); else select_clear();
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

static void save_step(void) {
    if (TE.step==TEXT_EDIT_HISTORY) {
        memmove(TE.steps,TE.steps+1,(TEXT_EDIT_HISTORY-1)*sizeof(*TE.steps));
        TE.step--;
    }
    TextEditStep *state=&TE.steps[TE.step++];
    memcpy(state->value,TE.value,sizeof(state->value));
    state->caret=TE.caret;state->anchor=TE.anchor;
    TE.num_steps=TE.step;
}

static void undo_text(bool redo) {
    // When the user first undoes, preserve the current draft as the redo end.
    if(!redo && TE.step==TE.num_steps && TE.step>0) {
        save_step();
        TE.step--;
    }
    int to=TE.step+(redo?1:-1);
    if(to<0 || to>=TE.num_steps) return;
    TE.step=to;
    TextEditStep *state=&TE.steps[to];
    memcpy(TE.value,state->value,sizeof(TE.value));
    TE.caret=state->caret;TE.anchor=state->anchor;
    TE.dirty=true;st_invalidate();
}

static void edit_range(int a, int b, const char *s, int n) {
    int len = (int)strlen(TE.value);
    if ((a==b && !n) || len - (b - a) + n >= TEXT_CAP) return;
    save_step();
    memmove(TE.value + a + n, TE.value + b, len - b + 1);
    if (n) memcpy(TE.value + a, s, n);
    TE.caret = TE.anchor = a + n;
    TE.dirty = true;
    st_invalidate();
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


static void layout(void) {
    const int fonts[]={FONT_FILE_INTER_REGULAR,FONT_FILE_INTER_SEMIBOLD,FONT_FILE_MONO_REGULAR};
    const u8 *font=asset_fonts()[fonts[TE.font]].data; stbtt_fontinfo face;
    stbtt_InitFont(&face,font,stbtt_GetFontOffsetForIndex(font,0));
    float scale=stbtt_ScaleForMappingEmToPixels(&face,TE.size);
    int ascent,descent,gap,space;stbtt_GetFontVMetrics(&face,&ascent,&descent,&gap);
    stbtt_GetCodepointHMetrics(&face,' ',&space,NULL);
    TE.line_h=(ascent-descent+gap)*scale; TE.width=MAX(10,TE.size*.5f);
    const char *s=TE.value; int row=0,prev=-1; float x=0;
    while (*s) {
        int p=(int)(s-TE.value),cp=text_utf8_next(&s);
        if (cp=='\n') {
            TE.x[p]=x*scale;TE.row[p]=row++;
            x=0;prev=-1; continue;
        }
        if(cp=='\t') {TE.x[p]=x*scale;TE.row[p]=row;x+=4*space;prev=-1;continue;}
        int g=stbtt_FindGlyphIndex(&face,cp),advance;
        if(prev>=0)x+=stbtt_GetGlyphKernAdvance(&face,prev,g);
        TE.x[p]=x*scale;TE.row[p]=row;
        stbtt_GetGlyphHMetrics(&face,g,&advance,NULL);x+=advance;prev=g;
        TE.width=MAX(TE.width,x*scale);
    }
    int end=(int)(s-TE.value);
    TE.x[end]=x*scale;TE.row[end]=row;TE.lines=row+1;
    if(TE.dirty) {
        item_free(&TE.draft);
        TE.draft=(Item){.kind=IT_TEXT,.m=TE.matrix,.alpha=1,.color=TE.color};
        text_rebuild(&TE.draft,TE.value,TE.font,TE.size);
        TE.dirty=false;
    }
}

static int closest(int a,int b,float x) {
    for(int p=a;p<b;) {
        int q=following(p);
        if(x<(TE.x[p]+TE.x[q])*.5f)return p;
        p=q;
    }
    return b;
}

static V2 screen(float x,float y){return st_screen(mat_ap(TE.matrix,v2(x,y)));}
static void edge(float x,float y,float a,float b,float w,Color c){dl_line(ui.dl,screen(x,y),screen(a,b),w,c);}

static void move_caret(V2 p,bool extend) {
    V2 local=mat_ap(mat_inv(TE.matrix),st_local(p));
    int row=CLAMP((int)floorf(local.y/TE.line_h),0,TE.lines-1),index=0;
    for(int i=0;i<row;i++)index=line_end(index)+1;
    TE.caret=closest(index,line_end(index),local.x);
    if(!extend)TE.anchor=TE.caret;
}

void text_tool(UiResp *re) {
    if (!re->pressed) return;
    V2 point=ui.left_press_event ? ui.left_press_pos : ui.in.mouse;
    V2 p=st_local(point);
    float tol=3*st_unit();
    Drawing *dr=st_drawing(false);
    int hit=-1;
    for(int i=dr?(int)arrlen(dr->items)-1:-1;i>=0;i--) {
        Item *it=&dr->items[i];
        if(it->kind==IT_TEXT && p.x>=it->bx0-tol && p.x<=it->bx1+tol && p.y>=it->by0-tol && p.y<=it->by1+tol) {hit=i;break;}
    }
    text_open(hit,p);
    if(hit>=0 && TE.open) {layout();move_caret(point,false);TE.dragging=true;}
}

static bool key(int k){return ui.in.key_pressed[k];}

bool text_stage_input(UiResp *re, Rect stage) {
    if (!TE.open) return false;
    if (!valid()) {close_text();return false;}
    if(app_modal()) {text_finish(true);return false;}
    layout();
    V2 point=ui.left_press_event ? ui.left_press_pos : ui.in.mouse;
    if (ui.in.pressed[MB_LEFT] && !ui.popup) {
        if(!rect_has(stage,point)) {
            if(!rect_has(TE.props,point) && !rect_has(TE.palette,point)) {text_finish(true);return false;}
        } else if(re->pressed) {
            V2 p=mat_ap(mat_inv(TE.matrix),st_local(point));
            float tol=3*st_unit()/MAX(.001f,mat_scalef(TE.matrix));
            if(p.x < -tol || p.y < -tol || p.x > TE.width+tol || p.y > TE.line_h*TE.lines+tol) {
                text_finish(true);
                return false;
            }
            move_caret(point,(ui.in.mods&MOD_SHIFT)!=0); TE.dragging=true;
        }
    }
    if(TE.dragging && re->held)move_caret(ui.in.mouse,true);
    if(!ui.in.down[MB_LEFT])TE.dragging=false;
    ui.focus=ui_id("stage-text");
    if(ui.popup)return true;
    if(key(SAPP_KEYCODE_ESCAPE)){close_text();return true;}
    if((ui.in.mods&MOD_CTRL) && (key(SAPP_KEYCODE_ENTER)||key(SAPP_KEYCODE_KP_ENTER))){
        text_finish(true);return true;
    }
    bool ctrl = (ui.in.mods & MOD_CTRL) != 0, shift = (ui.in.mods & MOD_SHIFT) != 0;
    int a = MIN(TE.caret, TE.anchor), b = MAX(TE.caret, TE.anchor);
    if (ctrl && key(SAPP_KEYCODE_Z)) undo_text(shift);
    else if(ctrl && key(SAPP_KEYCODE_Y)) undo_text(true);
    else if (ctrl && key(SAPP_KEYCODE_A)) { TE.anchor = 0; TE.caret = (int)strlen(TE.value); }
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
        else if (key(SAPP_KEYCODE_UP) && start > 0) p = closest(line_start(start-1), start-1, TE.x[p]);
        else if (key(SAPP_KEYCODE_DOWN) && TE.value[end]) p = closest(end+1, line_end(end+1), TE.x[p]);
        if (p != TE.caret) { TE.caret = p; if (!shift) TE.anchor = p; }
        if (!ctrl && (key(SAPP_KEYCODE_ENTER) || key(SAPP_KEYCODE_KP_ENTER))) edit_char('\n');
        for (int i = 0; i < ui.in.nchars; i++) if (ui.in.chars[i] >= 32 && ui.in.chars[i] != 127) edit_char(ui.in.chars[i]);
    }

    ui.in.nchars=0;
    return true;
}

void text_stage_overlay(void) {
    if(!valid())return;
    layout();
    float w=TE.width,h=TE.line_h*TE.lines;
    edge(-3,-3,w+3,-3,1,C_AC); edge(w+3,-3,w+3,h+3,1,C_AC);
    edge(w+3,h+3,-3,h+3,1,C_AC); edge(-3,h+3,-3,-3,1,C_AC);
    int lo=MIN(TE.caret,TE.anchor),hi=MAX(TE.caret,TE.anchor);
    for(int a=0;;) {
        int b=line_end(a),u=MAX(a,lo),v=MIN(b,hi);
        if(v>u || (hi>b && lo<=b && TE.value[b])) {
            float y=TE.row[a]*TE.line_h;
            float x0=TE.x[u], x1=TE.x[v]+(hi>b && TE.value[b]?TE.size*.25f:0);
            V2 p=screen(x0,y),q=screen(x1,y),r=screen(x1,y+TE.line_h),s=screen(x0,y+TE.line_h);
            dl_tri(ui.dl,p,q,r,hexa(0x6569e8,0x55));dl_tri(ui.dl,p,r,s,hexa(0x6569e8,0x55));
        }
        if(!TE.value[b])break;
        a=b+1;
    }
    if(!ui.popup && fmod(ui.time,1.0)<.72) {
        float x=TE.x[TE.caret],y=TE.row[TE.caret]*TE.line_h;
        edge(x,y,x,y+TE.line_h,3,hex(0xfdfbff));
        edge(x,y,x,y+TE.line_h,1.4f,hex(0x593be0));
    }
}

// Shallow item views valid until this synchronous viewport render is queued.
Drawing *text_stage_preview(const Layer **layer,int *frame) {
    if(!valid())return NULL;
    layout();
    Drawing *dr=st_drawing(false);
    arrsetlen(TE.preview.items,0);
    for(int i=0;dr && i<arrlen(dr->items);i++) {
        if(i==TE.item) {
            if(TE.draft.text)arrput(TE.preview.items,TE.draft);
        } else arrput(TE.preview.items,dr->items[i]);
    }
    if(TE.item<0 && TE.draft.text)arrput(TE.preview.items,TE.draft);
    *layer=doc_active(app.doc);*frame=TE.frame;
    return &TE.preview;
}

float text_properties(Rect r) {
    if(!valid())return 0;
    TE.props=rect(r.x,r.y,r.w,106);
    int f=ui_dropdown(ui_id("stage-text-font"),rect(r.x,r.y,r.w,30),
                      (const char **)TEXT_FONT_NAMES,TEXT_FONT_COUNT,TE.font);
    float root=sqrtf(TE.size);
    float slider=ui_slider(ui_id("stage-text-size"),rect(r.x,r.y+37,r.w-63,24),root,sqrtf(2),32);
    float size=slider==root ? TE.size : slider*slider;
    if (size != TE.size) size=roundf(size);
    char px[20]; snprintf(px,sizeof(px),"%.0f px",TE.size);
    font_draw_in(ui.dl,F_UI,rect(r.x+r.w-54,r.y+34,54,30),ALIGN_RIGHT,px,C_TX);
    bool use=ui_text_button(ui_id("stage-text-fill"),rect(r.x,r.y+71,92,28),"Use Fill",false);
    dl_rrect(ui.dl,rect(r.x+103,r.y+75,19,19),4,TE.color);
    if(f!=TE.font || size!=TE.size || use) {
        TE.font=f;TE.size=size;
        if(use)TE.color=col_alpha(app.fill,app.alpha);
        TE.dirty=true;st_invalidate();
    }
    return 111;
}

void text_color_panel(Rect r) { if(valid()) TE.palette=r; }
void text_set_color(Color color) {
    if(valid() && TE.color!=color) { TE.color=color;TE.dirty=true;st_invalidate(); }
}
