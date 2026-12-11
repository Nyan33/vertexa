// Sounds and playback. Audio layers point at sounds in a bank that lives for the whole session, so undo
// snapshots share them; documents embed the original files. Playback mixes every audible audio layer
// through sokol_audio (WASAPI) and, while it runs, its clock drives the frame, so lip sync doesn't drift.
#include "doc/doc.h"
#include "audio/audio.h"
#include "sokol/sokol_audio.h"
#include "sokol/sokol_log.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
// The existing audio callback must remain non-blocking.
typedef pthread_rwlock_t SRWLOCK;
#define SRWLOCK_INIT PTHREAD_RWLOCK_INITIALIZER
#define TryAcquireSRWLockExclusive(lock) (pthread_rwlock_trywrlock(lock) == 0)
#define AcquireSRWLockExclusive(lock) pthread_rwlock_wrlock(lock)
#define AcquireSRWLockShared(lock) pthread_rwlock_rdlock(lock)
#define ReleaseSRWLockExclusive(lock) pthread_rwlock_unlock(lock)
#define ReleaseSRWLockShared(lock) pthread_rwlock_unlock(lock)
#endif

int audio_decode(const unsigned char *data, unsigned size, float **out, int *rate);

/* ── the bank ── */

static Sound *BANK[256];
static int NB, NEXT_ID = 1;

int sound_add(const char *name, const u8 *data, u32 size, char *err, int cap) {
    if (NB >= 256) { snprintf(err, (size_t)cap, "Too many sounds in this session"); return 0; }
    float *pcm; int rate;
    int frames = audio_decode(data, size, &pcm, &rate);
    if (!frames) { snprintf(err, (size_t)cap, "Vertexa reads WAV, MP3 and OGG sound files"); return 0; }
    Sound *s = calloc(1, sizeof(Sound));
    s->id = NEXT_ID++;
    snprintf(s->name, sizeof(s->name), "%s", name);
    s->data = malloc(size); memcpy(s->data, data, size); s->size = size;
    s->pcm = pcm; s->nframes = frames; s->rate = rate;
    // waveform: the loudest sample of every SOUND_PEAK frames
    s->npeaks = frames / SOUND_PEAK + 1;
    s->peaks = calloc((size_t)s->npeaks, sizeof(float));
    for (int i = 0; i < frames; i++) {
        float a = MAX(fabsf(pcm[2 * i]), fabsf(pcm[2 * i + 1]));
        float *pk = &s->peaks[i / SOUND_PEAK];
        if (a > *pk) *pk = a;
    }
    BANK[NB++] = s;
    return s->id;
}

Sound *sound_get(int id) {
    for (int i = 0; i < NB; i++) if (BANK[i]->id == id) return BANK[i];
    return NULL;
}

float sound_peak(const Sound *s, double t0, double t1) {   // loudest between two times (seconds)
    int a = (int)(t0 * s->rate) / SOUND_PEAK, b = (int)(t1 * s->rate) / SOUND_PEAK;
    a = MAX(a, 0); b = MIN(b, s->npeaks - 1);
    float m = 0;
    for (int i = a; i <= b; i++) m = MAX(m, s->peaks[i]);
    return m;
}

/* ── playback ── */

typedef struct { const Sound *s; double start; } Voice;   // start: timeline seconds where the sound begins

enum { AUDIO_IDLE, AUDIO_PLAY, AUDIO_SCRUB };
static SRWLOCK mix_lock = SRWLOCK_INIT;
static struct {
    bool ready;
    int rate;
    Voice v[32]; int nv, mode;
    double t0;
    long long sent, limit;
} MX;

static void stream(float *buf, int frames, int channels) {
    memset(buf, 0, sizeof(float) * (size_t)frames * (size_t)channels);
    // Do not block the device thread while the UI switches to another frame.
    if (!TryAcquireSRWLockExclusive(&mix_lock)) return;
    if (MX.mode == AUDIO_IDLE) { ReleaseSRWLockExclusive(&mix_lock); return; }
    int n = frames;
    const bool scrub = MX.mode == AUDIO_SCRUB;
    if (scrub) n = (int)MIN((long long)frames, MX.limit - MX.sent);
    for (int i = 0; i < n; i++) {
        const long long p = MX.sent + i;
        double t = MX.t0 + (double)p / MX.rate;
        float l = 0, r = 0;
        for (int k = 0; k < MX.nv; k++) {
            const Sound *s = MX.v[k].s;
            double x = (t - MX.v[k].start) * s->rate;
            if (x < 0 || x >= s->nframes) continue;
            int j = (int)x, next = MIN(j + 1, s->nframes - 1);
            float f = (float)(x - j);
            l += lerpf(s->pcm[2 * j], s->pcm[2 * next], f);
            r += lerpf(s->pcm[2 * j + 1], s->pcm[2 * next + 1], f);
        }
        // Short fades limit clicks at the ends of scrub snippets.
        const float fade = (float)MAX(1, MX.rate / 300);
        float gain = scrub ? MIN(1.0f, (float)MIN(p, MX.limit - p - 1) / fade) : 1.0f;
        l = clampf(l * gain, -1, 1); r = clampf(r * gain, -1, 1);
        if (channels == 1) buf[i] = (l + r) * 0.5f;
        else { buf[i * channels] = l; buf[i * channels + 1] = r; }
    }
    MX.sent += n;
    if (scrub && MX.sent >= MX.limit) MX.mode = AUDIO_IDLE;
    ReleaseSRWLockExclusive(&mix_lock);
}

static bool device(void) {
    if (MX.ready) return saudio_isvalid() && MX.rate > 0;
    MX.ready = true;
    saudio_setup(&(saudio_desc){.num_channels = 2, .stream_cb = stream, .logger.func = slog_func});
    MX.rate = saudio_sample_rate();
    return saudio_isvalid() && MX.rate > 0;
}

static int collect_voices(Doc *d, Voice *voices, int cap) {
    int n = 0;
    Timeline *t = &d->scene;
    for (ptrdiff_t i = 0; i < arrlen(t->layers) && n < cap; i++) {
        Layer *l = &t->layers[i];
        if (l->type != LT_AUDIO || !l->sound || !arrlen(l->keys)) continue;
        bool hidden = l->hidden;
        for (int pid = l->parent, g = 0; pid && !hidden && g < 64; g++) {
            Layer *p = NULL;
            for (ptrdiff_t k = 0; k < arrlen(t->layers); k++) if (t->layers[k].id == pid) { p = &t->layers[k]; break; }
            if (!p) break;
            hidden = p->hidden; pid = p->parent;
        }
        Sound *s = sound_get(l->sound);
        if (hidden || !s) continue;
        voices[n++] = (Voice){s, (l->keys[0].f - 1) / (double)d->fps};
    }
    return n;
}

static bool audio_start(Doc *d, int frame, int mode) {
    if (d->nedit || d->fps <= 0) { audio_stop(); return false; }
    Voice voices[COUNT(MX.v)];
    const int n = collect_voices(d, voices, COUNT(voices));
    if (!n || !device()) { audio_stop(); return false; }
    AcquireSRWLockExclusive(&mix_lock);
    memcpy(MX.v, voices, (size_t)n * sizeof(*voices));
    MX.nv = n;
    MX.t0 = (MAX(frame, 1) - 1) / (double)d->fps;
    MX.sent = 0;
    MX.limit = mode == AUDIO_SCRUB ? MAX(1, (long long)llround(MX.rate / (double)d->fps)) : 0;
    MX.mode = mode;
    ReleaseSRWLockExclusive(&mix_lock);
    return true;
}

bool audio_play(Doc *d, int frame) { return audio_start(d, frame, AUDIO_PLAY); }
void audio_scrub(Doc *d, int frame) { audio_start(d, frame, AUDIO_SCRUB); }

void audio_stop(void) {
    AcquireSRWLockExclusive(&mix_lock);
    MX.mode = AUDIO_IDLE;
    ReleaseSRWLockExclusive(&mix_lock);
}

bool audio_playing(void) {
    AcquireSRWLockShared(&mix_lock);
    bool playing = MX.mode == AUDIO_PLAY;
    ReleaseSRWLockShared(&mix_lock);
    return playing;
}

// Timeline seconds being heard right now (sent frames minus the device buffer).
double audio_time(void) {
    double lag = MX.ready && saudio_isvalid() ? saudio_buffer_frames() / (double)MAX(1, MX.rate) : 0;
    AcquireSRWLockShared(&mix_lock);
    double time = MX.t0 + MAX(0.0, MX.sent / (double)MAX(1, MX.rate) - lag);
    ReleaseSRWLockShared(&mix_lock);
    return time;
}
void audio_shutdown(void) { if (MX.ready && saudio_isvalid()) saudio_shutdown(); }
