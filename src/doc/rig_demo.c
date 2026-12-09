// Original editable cut-out artwork for exercising the rig, not a flattened image.
#include "doc/doc.h"

static void polygon(Drawing *d, Color c, const V2 *p, int n) {
    Item it = {.kind = IT_FILL, .color = c};
    arrput(it.starts, 0);
    memcpy(arraddnptr(it.poly, n), p, (size_t)n * sizeof(*p));
    item_bounds(&it);
    arrput(d->items, it);
}

#define POLY(dr, c, ...) do { const V2 pts[] = {__VA_ARGS__}; polygon(dr, c, pts, COUNT(pts)); } while (0)
static void ellipse(Drawing *d, Color c, float x, float y, float rx, float ry) {
    V2 p[48];
    for (int i = 0; i < COUNT(p); i++) {
        float a = i * (2 * VX_PI / COUNT(p));
        p[i] = v2(x + cosf(a) * rx, y + sinf(a) * ry);
    }
    polygon(d, c, p, COUNT(p));
}

static Drawing *part(Doc *d, const char *name, int bone) {
    Layer *l = doc_add_layer(d, LT_VECTOR, name);
    d->scene.active = l->id;
    l->rig_bone = bone;
    l->len = l->keys[0].f + d->scene.len - 1;
    return &d->drawings[l->keys[0].d];
}

// A switch is one normal Graphic symbol. Each labelled key holds one drawing.
// The stage layer contains normal instances; no special rig-only exposure data.
static int variants(Doc *d, const char *name) { return doc_add_symbol(d, name, SYM_GRAPHIC); }

static Drawing *variant(Doc *d, int sym, int frame, const char *label) {
    Timeline *t = doc_symbol_tl(d, sym);
    Layer *l = &t->layers[0];
    if (frame > 1) doc_insert_key(d, &l, 1, frame, true);
    t->len = l->len = MAX(t->len, frame);
    Key *k = doc_key_at(l, frame);
    snprintf(k->label, sizeof(k->label), "%s", label);
    if (k->d < 0) k->d = doc_new_drawing(d);
    return &d->drawings[k->d];
}

static void switch_part(Doc *d, const char *name, int bone, int sym, int f1, int f2) {
    Drawing *dr = part(d, name, bone);
    arrput(dr->items, ((Item){.kind = IT_INSTANCE, .loop = LOOP_SINGLE, .sym = sym, .first = 1, .m = mat_id(), .alpha = 1}));
    Layer *l = doc_active(d);
    doc_pick_symbol_frame(d, l, f1, 0, 2, true);
    doc_pick_symbol_frame(d, l, f2, 0, 1, true);
}

static void eye(Drawing *d, float x, float y, Color ink, Color iris) {
    ellipse(d, ink, x, y, 29, 24);
    ellipse(d, hex(0xfffaff), x, y + 3, 25, 19);
    ellipse(d, iris, x + 3, y + 3, 14, 19);
    ellipse(d, hex(0x37274c), x + 4, y + 3, 8, 13);
    ellipse(d, hex(0xffffff), x - 2, y - 4, 5, 6);
    ellipse(d, hex(0xffe6f4), x + 10, y + 11, 3, 4);
}

Doc *rig_demo_doc(void) {
    Doc *d = doc_new();
    snprintf(d->name, sizeof(d->name), "Mika - Character Rig Demo");
    d->w = 720; d->h = 720; d->scene.len = 48; d->loop_on = true; d->loop_b = 48; d->bg = hex(0xece7f6);
    const Color ink = hex(0x292443), hair = hex(0x5e488b), light = hex(0xa186c5);
    const Color skin = hex(0xffd5c7), shirt = hex(0x455b89), pink = hex(0xe88bb3), white = hex(0xfaf0f6);
    int body = rig_add_bone(d, 0, v2(360, 500), v2(360, 360));
    int head = rig_add_bone(d, body, v2(360, 353), v2(360, 208));
    int lock = rig_add_bone(d, head, v2(466, 217), v2(525, 347));
    int shoulder = rig_add_bone(d, body, v2(454, 396), v2(506, 442));
    int wrist = rig_add_bone(d, shoulder, v2(506, 442), v2(553, 382));
    snprintf(d->bones[body-1].name,sizeof(d->bones[body-1].name),"Torso");
    snprintf(d->bones[head-1].name,sizeof(d->bones[head-1].name),"Head");
    snprintf(d->bones[lock-1].name,sizeof(d->bones[lock-1].name),"Hair");
    snprintf(d->bones[shoulder-1].name,sizeof(d->bones[shoulder-1].name),"Upper arm");
    snprintf(d->bones[wrist-1].name,sizeof(d->bones[wrist-1].name),"Forearm");


    Drawing *a = part(d, "Hair - behind", head);
    POLY(a, ink, {230,228},{256,150},{316,118},{412,123},{479,168},{501,280},{480,424},{426,364},{361,393},{302,388},{242,430},{254,317});
    POLY(a, hair, {241,229},{264,156},{320,126},{411,133},{467,177},{489,281},{474,398},{424,345},{357,381},{294,369},{251,404},{266,307});

    a = part(d, "Body and jacket", body);
    POLY(a, ink, {327,345},{394,345},{406,363},{454,385},{481,429},{463,594},{257,594},{239,459},{260,400},{316,373});
    POLY(a, shirt, {327,352},{391,353},{411,375},{448,391},{468,433},{454,582},{269,582},{251,455},{271,409},{322,378});
    POLY(a, skin, {335,319},{385,319},{389,376},{358,393},{331,373});
    POLY(a, white, {325,369},{357,388},{390,369},{421,391},{397,437},{359,421},{323,437},{299,392});
    POLY(a, pink, {359,398},{397,384},{396,418},{368,413},{387,449},{370,458},{354,419},{329,449},{314,440},{342,412},{319,419},{318,382});
    ellipse(a, ink, 360, 493, 7, 7); ellipse(a, ink, 360, 537, 7, 7);
    POLY(a, hex(0x7384ae), {274,423},{293,441},{303,554},{287,553});

    a = part(d, "Sleeve - upper arm", shoulder);
    POLY(a, ink, {439,375},{460,375},{518,422},{527,449},{501,468},{479,449},{432,413});
    POLY(a, shirt, {439,385},{459,383},{512,427},{517,448},{499,459},{485,442},{440,407});
    Warp *sleeve=warp_add(d,d->scene.active,rect(425,368,113,106));
    sleeve->corrective = (WarpCorrective){.driver=wrist,.angle=.50f,
        .offset={{0,0},{0,0},{0,0},{0,0},{0,0},{3,-3},{0,0},{3,0},{8,-7}}};
    a = part(d, "Forearm", wrist);
    POLY(a, ink, {486,431},{530,385},{563,402},{525,461},{507,469},{488,451});
    POLY(a, shirt, {492,436},{530,396},{551,414},{520,455},{508,461},{496,451});
    POLY(a, white, {527,399},{535,389},{557,408},{550,418});
    int hands = variants(d, "Hand drawings");
    a = variant(d, hands, 1, "Open");
    POLY(a, ink, {531,390},{546,358},{545,335},{554,329},{561,349},{567,326},{576,327},{577,347},{586,336},{594,342},{588,363},{582,382},{557,405});
    POLY(a, skin, {539,391},{553,356},{552,338},{557,352},{568,356},{572,331},{576,354},{586,343},{588,350},{578,377},{556,399});
    a = variant(d, hands, 2, "Fist");
    POLY(a, ink, {531,390},{540,363},{549,353},{559,351},{565,344},{576,345},{583,350},{590,362},{586,379},{557,405});
    POLY(a, skin, {539,391},{546,366},{552,359},{562,358},{568,351},{575,351},{584,362},{581,377},{556,399});
    POLY(a, hex(0xe899a2), {551,362},{568,360},{574,367},{563,375},{560,373},{567,367},{555,367});
    switch_part(d, "Hand - Graphic symbol", wrist, hands, 33, 42);

    a = part(d, "Face", head);
    ellipse(a, ink, 360, 245, 108, 108);
    ellipse(a, skin, 360, 245, 102, 102);
    ellipse(a, hex(0xf1a9ad), 291, 281, 17, 7); ellipse(a, hex(0xf1a9ad), 429, 281, 17, 7);
    POLY(a, hex(0xf0a995), {358,272},{352,289},{363,289});
    int mouths = variants(d, "Mouth drawings");
    a = variant(d, mouths, 1, "Smile");
    POLY(a, ink, {340,305},{350,310},{367,310},{381,303},{373,315},{354,318},{346,315});
    POLY(a, pink, {351,313},{369,312},{363,316},{355,316});
    a = variant(d, mouths, 2, "Ah");
    ellipse(a, ink, 360, 309, 13, 11);
    ellipse(a, pink, 360, 314, 7, 4);
    switch_part(d, "Mouth - Graphic symbol", head, mouths, 15, 24);

    int eyes = variants(d, "Eye drawings");
    a = variant(d, eyes, 1, "Open");
    eye(a, 311, 251, ink, hex(0x8c79c3)); eye(a, 407, 251, ink, hex(0x8c79c3));
    POLY(a, ink, {279,222},{299,215},{321,215},{334,220},{319,220},{299,220});
    POLY(a, ink, {383,220},{399,216},{420,216},{437,223},{420,221},{400,221});
    a = variant(d, eyes, 2, "Blink");
    POLY(a, ink, {282,256},{300,250},{316,250},{338,255},{320,255},{302,256},{287,260});
    POLY(a, ink, {383,255},{401,250},{418,250},{436,257},{419,256},{403,255},{389,260});
    switch_part(d, "Eyes - Graphic symbol", head, eyes, 19, 22);

    a = part(d, "Fringe and hair clip", head);
    POLY(a, ink, {246,240},{243,186},{267,145},{313,118},{368,112},{417,124},{458,154},{478,195},{480,249},{457,236},{438,259},{427,216},{399,232},{404,192},{378,217},{382,179},{332,225},{343,195},{295,232},{305,200},{265,241},{258,269});
    POLY(a, hair, {252,231},{253,186},{273,151},{315,126},{367,119},{415,132},{450,159},{470,197},{473,236},{454,224},{440,245},{432,205},{409,219},{414,180},{385,202},{391,165},{340,209},{351,181},{306,217},{315,187},{270,224},{259,251});
    POLY(a, light, {273,162},{311,137},{359,129},{403,139},{362,139},{320,150},{293,170},{264,198});
    POLY(a, pink, {432,170},{451,183},{448,189},{430,176});
    POLY(a, white, {438,164},{457,177},{454,183},{435,170});

    a = part(d, "Loose side lock", lock);
    POLY(a, ink, {456,194},{473,192},{489,222},{502,274},{526,314},{551,327},{540,363},{514,377},{498,363},{510,348},{488,325},{475,286},{451,258});
    POLY(a, hair, {461,201},{470,201},{481,227},{494,277},{518,320},{542,332},{534,356},{516,368},{507,361},{518,347},{495,320},{482,283},{458,255});
    POLY(a, light, {481,261},{495,296},{516,327},{532,337},{519,336},{500,320},{488,294});

    // Two poses for a soft lock of hair: bone motion sets the root, the
    // cage bends the silhouette and highlights together at the free end.
    Warp *hair_warp = warp_add(d, d->scene.active, rect(446,190,108,193));
    WarpKey wind = {.frame=18};
    wind.offset[3]=v2(5,-2); wind.offset[4]=v2(8,-5); wind.offset[5]=v2(9,-7);
    wind.offset[6]=v2(6,-2); wind.offset[7]=v2(17,-8); wind.offset[8]=v2(23,-15);
    warp_put_key(d,hair_warp,wind);
    wind.frame=32;
    for (int i=0;i<WARP_POINTS;i++) wind.offset[i]=v2(-wind.offset[i].x*.60f,-wind.offset[i].y*.30f);
    warp_put_key(d,hair_warp,wind);
    warp_put_key(d,hair_warp,(WarpKey){.frame=48});

    rig_put_key(d, body, (RigKey){.frame=24,.angle=-0.05f,.offset={4,0}});
    rig_put_key(d, head, (RigKey){.frame=24,.angle=0.15f});
    rig_put_key(d, lock, (RigKey){.frame=20,.angle=-0.13f});
    rig_put_key(d, lock, (RigKey){.frame=31,.angle=0.12f});
    rig_put_key(d, shoulder, (RigKey){.frame=24,.angle=-0.12f});
    rig_put_key(d, wrist, (RigKey){.frame=12,.angle=-0.25f});
    rig_put_key(d, wrist, (RigKey){.frame=23,.angle=0.20f});
    rig_put_key(d, wrist, (RigKey){.frame=35,.angle=-0.23f});
    for (int i = 1; i <= 5; i++) rig_put_key(d, i, (RigKey){.frame=48});
    // Reach to a fixed point, lean away leaving the wrist planted, and
    // release back into the authored pose track without a pop at release.
    rig_put_key(d, body, (RigKey){.frame=35,.angle=-.07f,.offset={-18,3}});
    RigMatrix pose[RIG_MAX_BONES+1];
    rig_evaluate(d,24,pose);
    V2 target=mat_ap(pose[wrist].posed,v2(d->bones[wrist-1].length,0));
    rig_target_put(d,wrist,(RigTargetKey){.frame=24,.position=target,.enabled=true,.flip=true});
    rig_evaluate(d,43,pose);
    rig_put_key(d,shoulder,(RigKey){.frame=43,.angle=rig_pose_angle(d,shoulder,pose)});
    rig_put_key(d,wrist,(RigKey){.frame=43,.angle=rig_pose_angle(d,wrist,pose)});
    rig_target_put(d,wrist,(RigTargetKey){.frame=43,.position=target});
    d->scene.frame = 1;
    return d;
}
