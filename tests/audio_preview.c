// Feed the real mixer with a deterministic clip and pull buffers like the device does.
#undef NDEBUG
#include <assert.h>

#define STB_DS_IMPLEMENTATION
#include "stb/stb_ds.h"
#undef STB_DS_IMPLEMENTATION
#include "audio/audio.h"
#include "sokol/sokol_audio.h"
#include "sokol/sokol_log.h"

static void (*callback)(float *, int, int);
void saudio_setup(const saudio_desc *desc) { callback = desc->stream_cb; }
bool saudio_isvalid(void) { return callback != NULL; }
int saudio_sample_rate(void) { return 1000; }
int saudio_buffer_frames(void) { return 10; }
void saudio_shutdown(void) { callback = NULL; }
void slog_func(const char *tag, uint32_t level, uint32_t item, const char *msg, uint32_t line, const char *file, void *ud) {
    (void)tag; (void)level; (void)item; (void)msg; (void)line; (void)file; (void)ud;
}
int audio_decode(const unsigned char *data, unsigned size, float **out, int *rate) {
    (void)data; (void)size;
    *rate = 1000;
    *out = malloc(400 * sizeof(float));
    for (int i = 0; i < 200; i++) {
        (*out)[i * 2] = i < 40 ? 0.25f : 0.75f;
        (*out)[i * 2 + 1] = -(*out)[i * 2];
    }
    return 200;
}

int main(void) {
    Doc *d = doc_new();
    d->fps = 25; // 40 audio samples per timeline frame.
    char err[100];
    int sound = sound_add("test", (const u8 *)"x", 1, err, sizeof(err));
    Layer *folder = doc_add_layer(d, LT_FOLDER, "Folder");
    const int folder_id = folder->id;
    Layer *a = doc_add_layer(d, LT_AUDIO, "Audio");
    a->sound = sound;
    a->parent = folder_id;
    if (!arrlen(a->keys)) arrput(a->keys, ((Key){.d = -1}));
    a->keys[0].f = 2;

    float out[128];
    audio_scrub(d, 1);
    assert(callback && !audio_playing());
    callback(out, 64, 2);
    for (int i = 0; i < 128; i++) assert(out[i] == 0);

    audio_scrub(d, 3);
    assert(!audio_playing());
    callback(out, 64, 2);
    assert(out[0] == 0 && out[12] == 0.75f && out[13] == -0.75f);
    assert(out[78] == 0 && out[80] == 0 && out[126] == 0);
    callback(out, 64, 2);
    assert(out[12] == 0);

    audio_scrub(d, 3);
    audio_scrub(d, 2); // a new frame replaces, rather than queues behind, the old one.
    callback(out, 64, 2);
    assert(out[12] == 0.25f && !audio_playing());
    doc_layer(d, folder_id)->hidden = true;
    audio_scrub(d, 2);
    callback(out, 64, 2);
    assert(out[12] == 0);
    doc_layer(d, folder_id)->hidden = false;

    assert(audio_play(d, 2) && audio_playing());
    callback(out, 64, 2);
    assert(out[0] == 0.25f && out[80] == 0.75f);
    assert(audio_time() > 0.04);
    audio_stop();
    assert(!audio_playing());
    callback(out, 64, 2);
    assert(out[12] == 0);
    audio_shutdown();
    doc_free(d);
    puts("PASS: frame-bounded scrub, newest selection, muted folder and normal playback");
    return 0;
}
