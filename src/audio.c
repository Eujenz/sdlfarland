/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "audio.h"
#include "dlog.h"
#include <math.h>
#include "res.h"
#include "cue.h"
#include "u8file.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* MIDI backend: SDL2_mixer when FARLAND_USE_MIXER is defined (CMake
 * -DFARLAND_AUDIO=mixer, the default off Windows); otherwise winmm MCI on
 * Windows and a silent stub elsewhere. */
#if defined(_WIN32) && !defined(FARLAND_USE_MIXER)
#define USE_MCI 1
#include <windows.h>
#include <mmsystem.h>
#endif
#ifdef FARLAND_USE_MIXER
#include <SDL_mixer.h>
#endif

#ifndef _WIN32
#include <dirent.h>
#include <strings.h>
#endif

#define OUT_RATE   44100
#define AUDIO_CB_FRAMES 1024 /* SDL device buffer (audio_init want.samples) */
#define AUDIO_VCLOCK_PHASE 832 /* vclock: where in a device buffer the virtual mixer starts; centre of the 800 - 960 range in which all 17 steps of jobs_v28v29 fall inside 9 real runs (docs/testing/vclock.md) */
#define SECTOR     2352
#define MAX_SFX    12
#define MAX_TRACKS 99

typedef struct {
    int16_t *pcm;      /* interleaved stereo */
    uint32_t frames;
    uint32_t rate;
} Sample;

typedef struct {
    Sample   *smp;     /* owned */
    uint64_t  pos;     /* 32.32 fixed-point source frame position */
    int       active;
    int       loop;    /* wraps to the start at the end (ambient loop) */
    int       serial;  /* script WAVE handle (audio_play_wave), 0 = none */
    float     vol;     /* DirectSound SetVolume of this buffer (1 = 0 dB; PlayWave's 2nd argument is centi-dB, FS.EXE 0x409fd8 -> vtable +0x3c) */
    int       key;     /* BATTLEnn sound number (audio_play_battle_se): the exe has one buffer per number and restarts it, 0 = none */
} Chan;

static SDL_mutex *g_lock;
static SDL_AudioDeviceID g_dev;
static int g_inited, g_offline;

static Chan g_voice;
static Chan g_spell; /* the spell effect's own wave buffer (FS.EXE 0x45de54 / FS2 0x47010c): the effect lasts until it has finished */
static Chan g_sfx[MAX_SFX];
static Chan g_amb; /* looping map ambience (FS2 map 21 "spectate", FS.EXE 0x420cb2) */
static unsigned g_sfx_next;

static float g_master = 1, g_bgmv = 1, g_voicev = 1, g_sfxv = 1;
static float g_fade = 1; /* script BGM fade level (0F), MIDI back end only */

/* CD */
static int   g_ntracks;
static int   g_lba[MAX_TRACKS + 2];     /* track -> INDEX 01 sector inside its own data file, -1 = none */
static long  g_tlen[MAX_TRACKS + 2];    /* track -> length in sectors (to the next track of the same file, else the file end) */
static FILE *g_tfile[MAX_TRACKS + 2];   /* track -> its data file (shared by the tracks of one file) */
static FILE *g_files[CUE_MAX_FILES];
static int   g_nfiles;
static FILE *g_bin;                     /* non-NULL while an image is loaded (the first data file) */
static int   g_cd_active, g_cd_loop;
static int   g_cd_track;
static long  g_cd_sec, g_cd_len;        /* sectors read / track length */
static int16_t g_cd_buf[SECTOR * 8 / 2];/* 8 sectors, interleaved stereo */
static int   g_cd_buf_n, g_cd_buf_i;    /* in frames */

/* MIDI */
static volatile int g_midi_playing;
static int g_midi_loop;

static void sample_free(Sample *s)
{
    if (s) {
        free(s->pcm);
        free(s);
    }
}

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* Missing files are reported once per name: gameplay code replays the same
 * SFX on every hit, and some names (e.g. WAVE/SWING.WAV) exist only in the
 * other game's data folder. */
static void warn_missing_once(const char *relpath)
{
    static char seen[32][128];
    static int nseen;
    for (int i = 0; i < nseen; i++)
        if (!strcmp(seen[i], relpath))
            return;
    if (nseen < 32) {
        snprintf(seen[nseen], sizeof(seen[nseen]), "%s", relpath);
        nseen++;
    }
    fprintf(stderr, "audio: cannot load %s\n", relpath);
}

static Sample *sample_decode(const char *relpath);
static void play_trace(const char *kind, const char *rel);
static void bgm_stop_impl(void);

/* The gameplay SFX (top-level WAVE/NAME.WAV, played again and again: every footstep and swing) are decoded once; each play gets its own copy
 * (the callers change the rate and the channels free their sample).  Voice files in the stage folders are not cached. */
#define SMP_CACHE 64
static struct {
    char path[64];
    Sample *tmpl;
} g_smp_cache[SMP_CACHE];
static int g_smp_cache_n;

static Sample *sample_load(const char *relpath)
{
    const char *sl = strchr(relpath, '/');
    int top = sl && !strchr(sl + 1, '/') && !strchr(sl + 1, 92) && strlen(relpath) < sizeof(g_smp_cache[0].path);
    if (top)
        for (int i = 0; i < g_smp_cache_n; i++)
            if (!SDL_strcasecmp(g_smp_cache[i].path, relpath)) {
                const Sample *t = g_smp_cache[i].tmpl;
                Sample *c = calloc(1, sizeof(*c));
                if (!c)
                    return NULL;
                c->pcm = malloc((size_t)t->frames * 4 + 4);
                if (!c->pcm) {
                    free(c);
                    return NULL;
                }
                memcpy(c->pcm, t->pcm, (size_t)t->frames * 4);
                c->frames = t->frames;
                c->rate = t->rate;
                return c;
            }
    Sample *s = sample_decode(relpath);
    if (s && top && s->frames < 400000 && g_smp_cache_n < SMP_CACHE) {
        Sample *t = calloc(1, sizeof(*t));
        if (t) {
            t->pcm = malloc((size_t)s->frames * 4 + 4);
            if (t->pcm) {
                memcpy(t->pcm, s->pcm, (size_t)s->frames * 4);
                t->frames = s->frames;
                t->rate = s->rate;
                snprintf(g_smp_cache[g_smp_cache_n].path, sizeof(g_smp_cache[0].path), "%s", relpath);
                g_smp_cache[g_smp_cache_n++].tmpl = t;
            } else
                free(t);
        }
    }
    return s;
}

static Sample *sample_decode(const char *relpath)
{
    size_t sz;
    uint8_t *b = res_load(relpath, &sz);
    if (!b) {
        warn_missing_once(relpath);
        return NULL;
    }
    Sample *s = NULL;
    uint16_t fmt = 0, ch = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t *data = NULL;
    size_t dlen = 0;
    if (sz < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4))
        goto fail;
    size_t p = 12;
    while (p + 8 <= sz) {
        uint32_t cl = rd32(b + p + 4);
        const uint8_t *cd = b + p + 8;
        size_t avail = sz - (p + 8);
        if (!memcmp(b + p, "fmt ", 4) && avail >= 16) {
            fmt = rd16(cd); ch = rd16(cd + 2); rate = rd32(cd + 4); bits = rd16(cd + 14);
        } else if (!memcmp(b + p, "data", 4)) {
            data = cd;
            dlen = cl > avail ? avail : cl;
            break;
        }
        p += 8 + (size_t)cl + (cl & 1);
    }
    if (fmt != 1 || !data || !rate || (ch != 1 && ch != 2) || (bits != 8 && bits != 16))
        goto fail;
    size_t bps = (size_t)(bits / 8) * ch;
    uint32_t n = (uint32_t)(dlen / bps);
    s = calloc(1, sizeof(*s));
    if (!s)
        goto fail;
    s->pcm = malloc((size_t)n * 4 + 4);
    if (!s->pcm) {
        free(s);
        s = NULL;
        goto fail;
    }
    s->frames = n;
    s->rate = rate;
    for (uint32_t i = 0; i < n; i++) {
        int l, r;
        const uint8_t *q = data + i * bps;
        if (bits == 8) {
            l = (q[0] - 128) * 256;
            r = ch == 2 ? (q[1] - 128) * 256 : l;
        } else {
            l = (int16_t)rd16(q);
            r = ch == 2 ? (int16_t)rd16(q + 2) : l;
        }
        s->pcm[2 * i] = (int16_t)l;
        s->pcm[2 * i + 1] = (int16_t)r;
    }
fail:
    free(b);
    if (!s)
        fprintf(stderr, "audio: unsupported WAV %s\n", relpath);
    return s;
}

static void chan_set(Chan *c, Sample *s)
{
    sample_free(c->smp);
    c->smp = s;
    c->pos = 0;
    c->active = s != NULL;
    c->loop = 0;
    c->serial = 0;
    c->key = 0;
    c->vol = 1.f;
}

/* Mix one channel into acc (int32 stereo). Linear-interpolating resampler. */
static void chan_mix(Chan *c, int32_t *acc, int frames, float gain)
{
    if (!c->active || !c->smp)
        return;
    const Sample *s = c->smp;
    uint64_t step = ((uint64_t)s->rate << 32) / OUT_RATE;
    int g = (int)(gain * (c->vol > 0.f ? c->vol : 1.f) * 256);
    for (int i = 0; i < frames; i++) {
        uint32_t idx = (uint32_t)(c->pos >> 32);
        if (idx >= s->frames && c->loop && s->frames) {
            c->pos %= (uint64_t)s->frames << 32;
            idx = (uint32_t)(c->pos >> 32);
        }
        if (idx >= s->frames) {
            c->active = 0;
            break;
        }
        uint32_t nx = idx + 1 < s->frames ? idx + 1 : idx;
        int fr = (int)((c->pos >> 16) & 0xFFFF);
        int l0 = s->pcm[2 * idx], l1 = s->pcm[2 * nx];
        int r0 = s->pcm[2 * idx + 1], r1 = s->pcm[2 * nx + 1];
        int l = l0 + (int)(((int64_t)(l1 - l0) * fr) >> 16);
        int r = r0 + (int)(((int64_t)(r1 - r0) * fr) >> 16);
        acc[2 * i] += (l * g) >> 8;
        acc[2 * i + 1] += (r * g) >> 8;
        c->pos += step;
    }
}

/* ---------- CD streaming ---------- */
static int cd_refill(void)
{
    FILE *tf = g_tfile[g_cd_track];
    if (!g_bin || !tf)
        return 0;
    long remain = g_cd_len - g_cd_sec;
    if (remain <= 0) {
        if (!g_cd_loop)
            return 0;
        g_cd_sec = 0;
        remain = g_cd_len;
    }
    int n = remain > 8 ? 8 : (int)remain;
    long long off = (long long)(g_lba[g_cd_track] + g_cd_sec) * SECTOR;
#ifdef _WIN32
    if (_fseeki64(tf, off, SEEK_SET) != 0)
#else
    if (fseeko(tf, (off_t)off, SEEK_SET) != 0)
#endif
        return 0;
    size_t got = fread(g_cd_buf, SECTOR, (size_t)n, tf);
    if (got == 0)
        return 0;
    g_cd_sec += (long)got;
    g_cd_buf_n = (int)(got * SECTOR / 4);
    g_cd_buf_i = 0;
    return 1;
}

static void cd_mix(int32_t *acc, int frames, float gain)
{
    if (!g_cd_active)
        return;
    int g = (int)(gain * 256);
    for (int i = 0; i < frames; i++) {
        if (g_cd_buf_i >= g_cd_buf_n && !cd_refill()) {
            g_cd_active = 0;
            break;
        }
        acc[2 * i] += (g_cd_buf[2 * g_cd_buf_i] * g) >> 8;
        acc[2 * i + 1] += (g_cd_buf[2 * g_cd_buf_i + 1] * g) >> 8;
        g_cd_buf_i++;
    }
}

static void cd_close(void)
{
    g_cd_active = 0;
    for (int i = 0; i < g_nfiles; i++)
        if (g_files[i])
            fclose(g_files[i]);
    memset(g_files, 0, sizeof g_files);
    memset(g_tfile, 0, sizeof g_tfile);
    g_nfiles = 0;
    g_bin = NULL;
    g_ntracks = 0;
}

/* ---------- render / callback ---------- */
void audio_render(int16_t *out, int frames)
{
    int32_t acc[1024 * 2];
    while (frames > 0) {
        int n = frames > 1024 ? 1024 : frames;
        memset(acc, 0, (size_t)n * 8);
        SDL_LockMutex(g_lock);
        cd_mix(acc, n, g_bgmv * g_master);
        chan_mix(&g_voice, acc, n, g_voicev * g_master);
        chan_mix(&g_spell, acc, n, g_sfxv * g_master);
        for (int k = 0; k < MAX_SFX; k++)
            chan_mix(&g_sfx[k], acc, n, g_sfxv * g_master);
        chan_mix(&g_amb, acc, n, g_sfxv * g_master);
        SDL_UnlockMutex(g_lock);
        for (int i = 0; i < n * 2; i++) {
            int v = acc[i];
            out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        out += n * 2;
        frames -= n;
    }
}

static void SDLCALL sdl_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    audio_render((int16_t *)stream, len / 4);
}

int audio_init_offline(void)
{
    if (g_inited)
        return 0;
    g_lock = SDL_CreateMutex();
    g_offline = g_inited = 1;
    return g_lock ? 0 : -1;
}

int audio_init(void)
{
    if (g_inited)
        return 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "audio: SDL audio init failed: %s\n", SDL_GetError());
        return -1;
    }
    g_lock = SDL_CreateMutex();
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = OUT_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = AUDIO_CB_FRAMES;
    want.callback = sdl_cb;
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_dev) {
        fprintf(stderr, "audio: open device failed: %s\n", SDL_GetError());
        SDL_DestroyMutex(g_lock);
        g_lock = NULL;
        return -1;
    }
    g_inited = 1;
    SDL_PauseAudioDevice(g_dev, 0);
    return 0;
}

static void midi_stop(void);
static void midi_shutdown(void);

void audio_shutdown(void)
{
    if (!g_inited)
        return;
    audio_stop_bgm();
    midi_shutdown();
    if (g_dev)
        SDL_CloseAudioDevice(g_dev);
    g_dev = 0;
    chan_set(&g_voice, NULL);
    chan_set(&g_spell, NULL);
    for (int k = 0; k < MAX_SFX; k++)
        chan_set(&g_sfx[k], NULL);
    chan_set(&g_amb, NULL);
    cd_close();
    for (int i = 0; i < g_smp_cache_n; i++)
        sample_free(g_smp_cache[i].tmpl);
    g_smp_cache_n = 0;
    SDL_DestroyMutex(g_lock);
    g_lock = NULL;
    g_inited = g_offline = 0;
}

/* ---------- voice / sfx ---------- */
int audio_play_voice(const char *relpath)
{
    if (!g_inited)
        return -1;
    Sample *s = sample_load(relpath);
    if (!s)
        return -1;
    play_trace("voice", relpath);
    SDL_LockMutex(g_lock);
    /* Deliberate deviation (owner decision): a new voice interrupts the playing one. The original (0x409df0) never stops the old buffer and the two overlap. */
    chan_set(&g_voice, s);
    SDL_UnlockMutex(g_lock);
    return 0;
}

/* The spell effect's wave (MAGICnn.WAV): own buffer, replayed from the start by every call; audio_spell_playing() is the
 * "status & DSBSTATUS_PLAYING" test of the effect's end gate (FS.EXE 0x420fa1, FS2 0x428b11). */
static float vol_from_att(int att_cdb);
int audio_play_spell_att(const char *relpath, int att_cdb)
{
    if (!g_inited)
        return -1;
    Sample *s = sample_load(relpath);
    if (!s)
        return -1;
    play_trace("spell", relpath);
    SDL_LockMutex(g_lock);
    chan_set(&g_spell, s);
    g_spell.vol = vol_from_att(att_cdb);
    SDL_UnlockMutex(g_lock);
    return 0;
}

int audio_play_spell(const char *relpath)
{
    return audio_play_spell_att(relpath, 0);
}

int audio_spell_playing(void)
{
    int r;
    if (!g_inited)
        return 0;
    SDL_LockMutex(g_lock);
    r = g_spell.active;
    SDL_UnlockMutex(g_lock);
    return r;
}

void audio_stop_spell(void)
{
    if (!g_inited)
        return;
    SDL_LockMutex(g_lock);
    chan_set(&g_spell, NULL);
    SDL_UnlockMutex(g_lock);
}

int audio_voice_playing(void)
{
    if (!g_inited)
        return 0;
    SDL_LockMutex(g_lock);
    int r = g_voice.active;
    SDL_UnlockMutex(g_lock);
    return r;
}

/* FARLAND_AUDIO_TRACE=1: one stderr line per sound started ("audio: play <kind> <file>"), for the SE probe in tools/ (docs/engine/audio.md) */
static unsigned g_play_count;
static void play_trace(const char *kind, const char *rel)
{
    static int on = -1;
    g_play_count++;
    if (g_dl_on)
        dl_se(kind, rel);
    if (on < 0)
        on = SDL_getenv("FARLAND_AUDIO_TRACE") != NULL;
    if (on)
        fprintf(stderr, "audio: play %s %s\n", kind, rel ? rel : "-");
}
unsigned audio_play_count(void) { return g_play_count; }

/* The "(n)" sound events of the APD scripts (FS.EXE 0x425613 / 0x423b2c): WAVE\BATTLEnn.WAV.  The exe keeps one DirectSound buffer per number
 * (0x425764 finds or loads it) and starts it with 0x409da3: a buffer that is still playing is rewound, so five units taking a step at
 * once are one footstep, and a second hit restarts the hit sound. */
void audio_play_battle_se(int n)
{
    if (!g_inited || n < 1 || n > 99)
        return;
    char rel[40];
    snprintf(rel, sizeof(rel), "WAVE/BATTLE%02d.WAV", n);
    Sample *s = sample_load(rel);
    if (!s)
        return;
    play_trace("battle", rel);
    SDL_LockMutex(g_lock);
    int k = -1;
    for (int i = 0; i < MAX_SFX; i++)
        if (g_sfx[i].active && g_sfx[i].key == n) {
            k = i;
            break;
        }
    for (int i = 0; i < MAX_SFX && k < 0; i++)
        if (!g_sfx[i].active)
            k = i;
    for (int i = 0; i < MAX_SFX && k < 0; i++)
        if (!g_sfx[i].loop)
            k = i;
    if (k < 0)
        k = (int)(g_sfx_next++ % MAX_SFX);
    chan_set(&g_sfx[k], s);
    g_sfx[k].key = n;
    SDL_UnlockMutex(g_lock);
}

/* A preloaded buffer played BY HANDLE (FS.EXE 0x409da3(buffer, 0): a buffer that is still playing is stopped, rewound and started again) at SetVolume
 * -att_cdb. `key` (>= 100) names the buffer: the EXP meter's "meter" and "levelup". */
static float vol_from_att(int att_cdb);
int audio_play_buffer(const char *relpath, int key, int att_cdb)
{
    if (!g_inited)
        return -1;
    Sample *s = sample_load(relpath);
    if (!s)
        return -1;
    play_trace("buffer", relpath);
    SDL_LockMutex(g_lock);
    int k = -1;
    for (int i = 0; i < MAX_SFX; i++)
        if (g_sfx[i].active && g_sfx[i].key == key) {
            k = i;
            break;
        }
    for (int i = 0; i < MAX_SFX && k < 0; i++)
        if (!g_sfx[i].active)
            k = i;
    for (int i = 0; i < MAX_SFX && k < 0; i++)
        if (!g_sfx[i].loop)
            k = i;
    if (k < 0)
        k = (int)(g_sfx_next++ % MAX_SFX);
    chan_set(&g_sfx[k], s);
    g_sfx[k].key = key;
    g_sfx[k].vol = vol_from_att(att_cdb);
    SDL_UnlockMutex(g_lock);
    return 0;
}

int audio_play_sfx(const char *relpath)
{
    if (!g_inited)
        return -1;
    Sample *s = sample_load(relpath);
    if (!s)
        return -1;
    play_trace("sfx", relpath);
    SDL_LockMutex(g_lock);
    int k = -1;
    for (int i = 0; i < MAX_SFX; i++)
        if (!g_sfx[i].active) {
            k = i;
            break;
        }
    if (k < 0)
        k = (int)(g_sfx_next++ % MAX_SFX);
    chan_set(&g_sfx[k], s);
    SDL_UnlockMutex(g_lock);
    return 0;
}

/* Script WAVE (FS.EXE 0x40e010 / FS2 slot table): returns a handle (> 0) usable with audio_wave_alive / audio_wave_stop, or -1.
 * loop = the `*name` flag (DirectSound Play with DSBPLAY_LOOPING: the buffer never ends until it is stopped). A voice uses the voice channel. */
static int g_wave_serial;
int audio_play_wave(const char *relpath, int loop, int voice)
{
    if (!g_inited)
        return -1;
    Sample *s = sample_load(relpath);
    if (!s)
        return -1;
    play_trace(voice ? "voice" : "wave", relpath);
    SDL_LockMutex(g_lock);
    Chan *c;
    if (voice) {
        c = &g_voice;
    } else {
        int k = -1;
        for (int i = 0; i < MAX_SFX && k < 0; i++)
            if (!g_sfx[i].active)
                k = i;
        for (int i = 0; i < MAX_SFX && k < 0; i++)
            if (!g_sfx[i].loop)
                k = i; /* never steal a running loop while a one-shot can go */
        if (k < 0)
            k = (int)(g_sfx_next++ % MAX_SFX);
        c = &g_sfx[k];
    }
    chan_set(c, s);
    c->loop = loop;
    c->serial = ++g_wave_serial;
    int h = c->serial;
    SDL_UnlockMutex(g_lock);
    return h;
}

static Chan *wave_find(int h)
{
    if (h <= 0)
        return NULL;
    if (g_voice.serial == h)
        return &g_voice;
    for (int k = 0; k < MAX_SFX; k++)
        if (g_sfx[k].serial == h)
            return &g_sfx[k];
    return NULL;
}

int audio_wave_alive(int h)
{
    int r;
    SDL_LockMutex(g_lock);
    Chan *c = wave_find(h);
    r = c && c->active;
    SDL_UnlockMutex(g_lock);
    return r;
}

void audio_wave_stop(int h)
{
    SDL_LockMutex(g_lock);
    Chan *c = wave_find(h);
    if (c)
        chan_set(c, NULL);
    SDL_UnlockMutex(g_lock);
}

int audio_wave_len_ms(int h)
{
    int r = 0;
    SDL_LockMutex(g_lock);
    Chan *c = wave_find(h);
    if (c && c->smp && c->smp->rate)
        r = (int)((uint64_t)c->smp->frames * 1000 / c->smp->rate);
    SDL_UnlockMutex(g_lock);
    return r;
}

/* Script WAVE slot table (FS2 0x40e010, V23 / V25).  `name` is the script operand: "" = stop slot 0, "*x" = loop (always slot 0, replaces what sits
 * there), else the first free slot of 16 (all full -> slot 0 is replaced).  A buffer that has stopped is only released by the slot's 1 s timer
 * (0x40e158, SetTimer at the Play call): a one-shot of L ms keeps its slot until start + ceil(L / 1000) s although the sound is over.  `now_ms` is the
 * script clock.  Returns the slot used (0..15), -1 for a stop or a failed load. */
typedef struct {
    int      h;       /* audio_play_wave handle, 0 = free */
    int      loop;
    uint32_t release; /* one-shot: first timer tick at or after the end of the sample */
} WSlot;
static WSlot g_ws[16];

static void wslot_free(int k)
{
    if (g_ws[k].h)
        audio_wave_stop(g_ws[k].h);
    g_ws[k].h = 0;
}

int audio_script_wave(const char *name, uint32_t now_ms)
{
    if (!name || !name[0]) {
        if (g_dl_on)
            dl_se("wave", ""); /* PlayWave with an empty name (the exe's call stops the looping buffer) */
        wslot_free(0);
        return -1;
    }
    int loop = name[0] == '*';
    char path[128];
    snprintf(path, sizeof(path), "WAVE/%s.WAV", loop ? name + 1 : name);
    for (char *p = path; *p; p++)
        if (*p == '\\')
            *p = '/';
    for (int k = 0; k < 16; k++) /* the 1 s timers that fired since the last call */
        if (g_ws[k].h && !g_ws[k].loop && (int32_t)(now_ms - g_ws[k].release) >= 0 && !audio_wave_alive(g_ws[k].h))
            g_ws[k].h = 0;
    int sl = 0;
    while (!loop && sl < 16 && g_ws[sl].h)
        sl++;
    if (loop || sl == 16) {
        wslot_free(0);
        sl = 0;
    }
    int h = audio_play_wave(path, loop, strchr(name, '\\') != NULL);
    if (h <= 0)
        return -1;
    int len = audio_wave_len_ms(h);
    g_ws[sl].h = h;
    g_ws[sl].loop = loop;
    g_ws[sl].release = now_ms + (uint32_t)((len + 999) / 1000 * 1000);
    return sl;
}

/* PlayWave(name, vol, loop): the second argument is the buffer's volume in 1/100 dB (0x409fd8 = SetVolume, vtable +0x3c); `att_cdb` is the attenuation
 * as a positive number (the exe passes -1400 for the map-19 thunder etc.). */
static float vol_from_att(int att_cdb) { return att_cdb > 0 ? powf(10.f, -(float)att_cdb / 2000.f) : 1.f; }

int audio_play_sfx_att(const char *relpath, int att_cdb)
{
    if (!g_inited)
        return -1;
    Sample *s = sample_load(relpath);
    if (!s)
        return -1;
    play_trace("sfx", relpath);
    SDL_LockMutex(g_lock);
    int k = -1;
    for (int i = 0; i < MAX_SFX; i++)
        if (!g_sfx[i].active) {
            k = i;
            break;
        }
    if (k < 0)
        k = (int)(g_sfx_next++ % MAX_SFX);
    chan_set(&g_sfx[k], s);
    g_sfx[k].vol = vol_from_att(att_cdb);
    SDL_UnlockMutex(g_lock);
    return 0;
}

/* Looping ambience on its own channel (a new one replaces the old; NULL stops). */
int audio_play_loop(const char *relpath, int att_cdb)
{
    if (!g_inited)
        return -1;
    Sample *s = relpath ? sample_load(relpath) : NULL;
    if (relpath && !s)
        return -1;
    SDL_LockMutex(g_lock);
    chan_set(&g_amb, s);
    g_amb.loop = s != NULL;
    g_amb.vol = vol_from_att(att_cdb);
    SDL_UnlockMutex(g_lock);
    return 0;
}

/* ---------- CUE ---------- */
/* MusicDevice 2 of the exe (a CD image is loaded): 0x42c74c does nothing, so BGM_FADE has no ramp and BGM_STOP never waits (V17: 28 ms from
 * the fade op to the next BGM op in the original on the CD back end, 1.25 s here before) */
int audio_cd_device(void)
{
    return g_inited && g_bin != NULL;
}

int audio_set_cd_image(const char *cue_path)
{
    if (!g_inited)
        return -1;
    SDL_LockMutex(g_lock);
    cd_close();
    SDL_UnlockMutex(g_lock);
    if (!cue_path)
        return 0;

    static CueSheet cs; /* large; audio_set_cd_image runs on the main thread only */
    char why[1200];
    if (cue_parse(cue_path, &cs, why, sizeof why) != 0) {
        fprintf(stderr, "audio: CD image not usable (%s): %s\n", why, cue_path);
        return -1;
    }
    FILE *files[CUE_MAX_FILES] = {0};
    for (int i = 0; i < cs.nfiles; i++)
        files[i] = u8_fopen(cs.path[i], "rb");
    SDL_LockMutex(g_lock);
    memcpy(g_files, files, sizeof g_files);
    g_nfiles = cs.nfiles;
    g_ntracks = cs.ntracks;
    for (int t = 0; t < MAX_TRACKS + 2; t++) {
        g_lba[t] = -1;
        g_tlen[t] = 0;
        g_tfile[t] = NULL;
    }
    for (int t = 1; t <= cs.ntracks; t++) {
        int fi = cs.file[t];
        if (fi < 0 || !files[fi])
            continue;
        long long end = cs.sectors[fi];
        for (int u = t + 1; u <= cs.ntracks; u++)
            if (cs.file[u] == fi) {
                end = cs.lba[u];
                break;
            }
        g_lba[t] = cs.lba[t];
        g_tlen[t] = (long)(end - cs.lba[t]);
        g_tfile[t] = files[fi];
    }
    g_bin = files[0];
    for (int i = 0; !g_bin && i < cs.nfiles; i++)
        g_bin = files[i];
    SDL_UnlockMutex(g_lock);
    if (!g_bin) {
        fprintf(stderr, "audio: cannot open the CD data file: %s\n", cs.path[0]);
        return -1;
    }
    return 0;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* ---------- MIDI ---------- */
#ifdef USE_MCI
/* Windows MIDI back end: an own Standard MIDI File player on midiOut.  The earlier MCI "sequencer" device plays into the MIDI Mapper, and
 * on a PC that has the new Windows MIDI Services (or no mapper at all) it reports success and makes no sound.  Here the output device is
 * chosen by name ("Microsoft GS Wavetable Synth", else device 0, else the mapper) and opened explicitly, the notes are timed by a thread,
 * volume and fades are CC7 (channel volume) like the exe's own SMF player (FS.EXE 0x42b415), and looping / the end of a song need no MCI
 * round trip (which stalled the main loop for 70-100 ms). */
typedef struct {
    uint32_t ms;      /* due time since the start of the song */
    uint32_t msg;     /* short message: status | d1 << 8 | d2 << 16; 0 for a SysEx */
    uint32_t sx_off;  /* SysEx: offset in g_sx, length */
    uint32_t sx_len;
} MEv;

static MEv *g_ev;
static int g_nev;
static uint8_t *g_sx;
static uint32_t g_song_ms;
static HMIDIOUT g_hmo;
static int g_hmo_id = -2;
static SDL_mutex *g_mm_mx; /* guards every midiOut call and the volume state */
static SDL_Thread *g_mthr;
static volatile int g_mquit;
static uint8_t g_chvol[16] = {100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100}; /* CC7 the song asked for */
static int g_chsent[16];
static unsigned g_midi_sent;

unsigned audio_midi_sent(void) { return g_midi_sent; }

static float midi_scale(void) { return g_bgmv * g_master * g_fade; }

static void mm_short(uint32_t msg)
{
    midiOutShortMsg(g_hmo, msg);
    g_midi_sent++;
}

/* CC7 of one channel scaled by the BGM volume x master x fade */
static void mm_send_vol(int ch, int force)
{
    int v = (int)(g_chvol[ch] * midi_scale() + 0.5f);
    if (v > 127)
        v = 127;
    if (!force && g_chsent[ch] == v)
        return;
    g_chsent[ch] = v;
    mm_short(0xB0u | (unsigned)ch | 7u << 8 | (unsigned)v << 16);
}

static void midi_apply_volume(void)
{
    if (!g_mm_mx || !g_hmo)
        return;
    SDL_LockMutex(g_mm_mx);
    for (int ch = 0; ch < 16; ch++)
        mm_send_vol(ch, 0);
    SDL_UnlockMutex(g_mm_mx);
}

static void mm_silence(void) /* all sound off, all notes off, sustain off on every channel */
{
    if (!g_hmo)
        return;
    for (int ch = 0; ch < 16; ch++) {
        mm_short(0xB0u | (unsigned)ch | 64u << 8);
        mm_short(0xB0u | (unsigned)ch | 123u << 8);
        mm_short(0xB0u | (unsigned)ch | 120u << 8);
    }
}

static void mm_sysex(const uint8_t *d, uint32_t n)
{
    MIDIHDR h;
    uint8_t *buf = malloc(n);
    if (!buf)
        return;
    memcpy(buf, d, n);
    memset(&h, 0, sizeof(h));
    h.lpData = (LPSTR)buf;
    h.dwBufferLength = h.dwBytesRecorded = n;
    if (midiOutPrepareHeader(g_hmo, &h, sizeof(h)) == MMSYSERR_NOERROR) {
        if (midiOutLongMsg(g_hmo, &h, sizeof(h)) == MMSYSERR_NOERROR) {
            g_midi_sent++;
            for (int i = 0; i < 200 && !(h.dwFlags & MHDR_DONE); i++)
                Sleep(1);
        }
        midiOutUnprepareHeader(g_hmo, &h, sizeof(h));
    }
    free(buf);
}

static int mev_cmp(const void *a, const void *b)
{
    const MEv *x = a, *y = b;
    if (x->ms != y->ms)
        return x->ms < y->ms ? -1 : 1;
    return (x > y) - (x < y); /* qsort is not stable: the original order breaks ties (the array index) */
}

typedef struct {
    uint32_t tick, seq;
    uint32_t msg, sx_off, sx_len;
} RawEv;

static int raw_cmp(const void *a, const void *b)
{
    const RawEv *x = a, *y = b;
    if (x->tick != y->tick)
        return x->tick < y->tick ? -1 : 1;
    return x->seq < y->seq ? -1 : x->seq > y->seq;
}

typedef struct {
    MEv *ev;
    int n;
    uint8_t *sx;
    uint32_t sxn, ms; /* SysEx bytes, length of the file in ms */
} Smf;

static void smf_free(Smf *f)
{
    free(f->ev);
    free(f->sx);
    memset(f, 0, sizeof(*f));
}

static uint32_t g_loop_ms; /* where the song proper starts on the timeline (after the GS set-up file) */
static int g_loop_i;       /* first event of the song proper */

static void song_free(void)
{
    free(g_ev);
    free(g_sx);
    g_ev = NULL;
    g_sx = NULL;
    g_nev = 0;
}

/* Parse an SMF (format 0 / 1) into one list of timed events.  Returns 0 on success. */
static int smf_parse(const uint8_t *d, size_t sz, Smf *out)
{
    uint32_t song_ms;
    if (sz < 14 || memcmp(d, "MThd", 4))
        return -1;
    int ntrk = (d[10] << 8) | d[11];
    int div = (d[12] << 8) | d[13];
    if (div <= 0 || (div & 0x8000))
        return -1;
    size_t cap = 4096, n = 0, sxcap = 4096, sxn = 0;
    RawEv *raw = malloc(cap * sizeof(RawEv));
    uint8_t *sx = malloc(sxcap);
    uint32_t *tt = malloc(sizeof(uint32_t) * 2 * 4096);
    int nt = 0;
    uint32_t endtick = 0, seq = 0;
    if (!raw || !sx || !tt) {
        free(raw);
        free(sx);
        free(tt);
        return -1;
    }
    size_t p = 8 + be32(d + 4);
    for (int t = 0; t < ntrk && p + 8 <= sz; t++) {
        uint32_t len = be32(d + p + 4);
        const uint8_t *q = d + p + 8, *e = q + (p + 8 + len <= sz ? len : sz - p - 8);
        uint32_t tick = 0;
        int run = 0;
        while (q < e) {
            uint32_t dt = 0;
            while (q < e) {
                uint8_t b = *q++;
                dt = dt << 7 | (b & 0x7f);
                if (!(b & 0x80))
                    break;
            }
            tick += dt;
            if (q >= e)
                break;
            int st = *q;
            if (st & 0x80)
                q++;
            else
                st = run;
            if (st == 0xFF) {
                if (q >= e)
                    break;
                int ty = *q++;
                uint32_t l = 0;
                while (q < e) {
                    uint8_t b = *q++;
                    l = l << 7 | (b & 0x7f);
                    if (!(b & 0x80))
                        break;
                }
                if (ty == 0x51 && l == 3 && q + 3 <= e && nt < 4096) {
                    tt[2 * nt] = tick;
                    tt[2 * nt + 1] = (uint32_t)q[0] << 16 | q[1] << 8 | q[2];
                    nt++;
                }
                q += l;
                if (ty == 0x2F)
                    break;
            } else if (st == 0xF0 || st == 0xF7) {
                uint32_t l = 0;
                while (q < e) {
                    uint8_t b = *q++;
                    l = l << 7 | (b & 0x7f);
                    if (!(b & 0x80))
                        break;
                }
                if (q + l > e)
                    l = (uint32_t)(e - q);
                if (st == 0xF0 && l > 0) {
                    uint32_t total = l + 1;
                    if (sxn + total > sxcap) {
                        sxcap = (sxn + total) * 2;
                        sx = realloc(sx, sxcap);
                    }
                    if (n == cap) {
                        cap *= 2;
                        raw = realloc(raw, cap * sizeof(RawEv));
                    }
                    if (!sx || !raw)
                        return -1;
                    sx[sxn] = 0xF0;
                    memcpy(sx + sxn + 1, q, l);
                    raw[n++] = (RawEv){tick, seq++, 0, (uint32_t)sxn, total};
                    sxn += total;
                }
                q += l;
            } else if (st >= 0x80 && st < 0xF0) {
                run = st;
                int nd = ((st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0) ? 1 : 2;
                if (q + nd > e)
                    break;
                uint32_t msg = (uint32_t)st | (uint32_t)q[0] << 8 | (nd == 2 ? (uint32_t)q[1] << 16 : 0);
                q += nd;
                if (n == cap) {
                    cap *= 2;
                    raw = realloc(raw, cap * sizeof(RawEv));
                    if (!raw)
                        return -1;
                }
                raw[n++] = (RawEv){tick, seq++, msg, 0, 0};
            } else {
                break; /* garbage: stop this track */
            }
        }
        if (tick > endtick)
            endtick = tick;
        p += 8 + len;
    }
    qsort(raw, n, sizeof(RawEv), raw_cmp);
    /* tempo map: sorted by tick (insertion sort, few entries) */
    for (int i = 1; i < nt; i++) {
        uint32_t a = tt[2 * i], b = tt[2 * i + 1];
        int j = i - 1;
        for (; j >= 0 && tt[2 * j] > a; j--) {
            tt[2 * j + 2] = tt[2 * j];
            tt[2 * j + 3] = tt[2 * j + 1];
        }
        tt[2 * j + 2] = a;
        tt[2 * j + 3] = b;
    }
    MEv *ev = malloc((n + 1) * sizeof(MEv));
    if (!ev) {
        free(raw);
        free(sx);
        free(tt);
        return -1;
    }
    double us = 0, cur = 500000;
    uint32_t last = 0;
    int ti = 0;
    for (size_t i = 0; i < n; i++) {
        while (ti < nt && tt[2 * ti] <= raw[i].tick) {
            us += (double)(tt[2 * ti] - last) * cur / div;
            last = tt[2 * ti];
            cur = tt[2 * ti + 1];
            ti++;
        }
        double at = us + (double)(raw[i].tick - last) * cur / div;
        ev[i] = (MEv){(uint32_t)(at / 1000.0), raw[i].msg, raw[i].sx_off, raw[i].sx_len};
    }
    while (ti < nt && tt[2 * ti] < endtick) {
        us += (double)(tt[2 * ti] - last) * cur / div;
        last = tt[2 * ti];
        cur = tt[2 * ti + 1];
        ti++;
    }
    song_ms = (uint32_t)((us + (double)(endtick - last) * cur / div) / 1000.0);
    if (n && ev[n - 1].ms > song_ms)
        song_ms = ev[n - 1].ms;
    free(raw);
    free(tt);
    (void)mev_cmp;
    out->ev = ev;
    out->n = (int)n;
    out->sx = sx;
    out->sxn = (uint32_t)sxn;
    out->ms = song_ms;
    return 0;
}

/* The exe plays two files per BGM (FS.EXE 0x41606e + the main loop 0x41b32a): midigmNN_gs.mid, a ~1 s Roland GS set-up file with no notes
 * (GM / GS reset, reverb, chorus), and as soon as that has finished midigmNN.mid, the song, which loops.  Playing only the _GS file is what
 * made the port silent.  Build one timeline: set-up events first, the song after them; a loop restarts at the song. */
static int song_load(int bgm_no)
{
    char rel[64];
    size_t sz = 0;
    Smf gs = {0}, sg = {0};
    snprintf(rel, sizeof(rel), "MIDI/BGM%02d_GS.MID", bgm_no);
    uint8_t *d = res_load(rel, &sz);
    if (d) {
        if (smf_parse(d, sz, &gs) != 0)
            fprintf(stderr, "audio: cannot parse %s\n", rel);
        free(d);
    }
    snprintf(rel, sizeof(rel), "MIDI/BGM%02d.MID", bgm_no);
    d = res_load(rel, &sz);
    if (!d || smf_parse(d, sz, &sg) != 0) {
        free(d);
        smf_free(&gs);
        fprintf(stderr, "audio: no MIDI song %s\n", rel);
        return -1;
    }
    free(d);
    MEv *ev = malloc(sizeof(MEv) * ((size_t)gs.n + (size_t)sg.n + 1));
    uint8_t *sx = malloc((size_t)gs.sxn + sg.sxn + 1);
    if (!ev || !sx) {
        free(ev);
        free(sx);
        smf_free(&gs);
        smf_free(&sg);
        return -1;
    }
    memcpy(ev, gs.ev, sizeof(MEv) * (size_t)gs.n);
    if (gs.sxn)
        memcpy(sx, gs.sx, gs.sxn);
    for (int i = 0; i < sg.n; i++) {
        ev[gs.n + i] = sg.ev[i];
        ev[gs.n + i].ms += gs.ms;
        ev[gs.n + i].sx_off += gs.sxn;
    }
    if (sg.sxn)
        memcpy(sx + gs.sxn, sg.sx, sg.sxn);
    song_free();
    g_ev = ev;
    g_nev = gs.n + sg.n;
    g_sx = sx;
    g_loop_i = gs.n;
    g_loop_ms = gs.ms;
    g_song_ms = gs.ms + sg.ms;
    smf_free(&gs);
    smf_free(&sg);
    return 0;
}

/* choose and open the output device: FARLAND_MIDI_DEVICE (number or name part), else "Microsoft GS Wavetable", else device 0, else the mapper */
static int midi_open_device(void)
{
    if (g_hmo)
        return 0;
    UINT nd = midiOutGetNumDevs();
    const char *want = SDL_getenv("FARLAND_MIDI_DEVICE");
    int cand[66], nc = 0;
    if (want && want[0]) {
        char *end;
        long v = strtol(want, &end, 10);
        if (*end == 0 && v >= -1 && v < (long)nd)
            cand[nc++] = (int)v;
        else
            for (UINT i = 0; i < nd; i++) {
                MIDIOUTCAPSA c;
                if (midiOutGetDevCapsA(i, &c, sizeof(c)) == MMSYSERR_NOERROR && SDL_strcasestr(c.szPname, want))
                    cand[nc++] = (int)i;
            }
    }
    for (UINT i = 0; i < nd && nc < 60; i++) {
        MIDIOUTCAPSA c;
        if (midiOutGetDevCapsA(i, &c, sizeof(c)) == MMSYSERR_NOERROR && SDL_strcasestr(c.szPname, "GS Wavetable"))
            cand[nc++] = (int)i;
    }
    for (UINT i = 0; i < nd && nc < 60; i++)
        cand[nc++] = (int)i;
    cand[nc++] = (int)MIDI_MAPPER;
    for (int k = 0; k < nc; k++) {
        HMIDIOUT h = NULL;
        MMRESULT r = midiOutOpen(&h, (UINT)cand[k], 0, 0, CALLBACK_NULL);
        char name[64] = "mapper";
        if (cand[k] >= 0) {
            MIDIOUTCAPSA c;
            if (midiOutGetDevCapsA((UINT)cand[k], &c, sizeof(c)) == MMSYSERR_NOERROR)
                snprintf(name, sizeof(name), "%s", c.szPname);
        }
        if (r == MMSYSERR_NOERROR) {
            g_hmo = h;
            g_hmo_id = cand[k];
            fprintf(stderr, "audio: MIDI out device %d \"%s\" (%u devices)\n", cand[k], name, nd);
            return 0;
        }
        fprintf(stderr, "audio: midiOutOpen(%d \"%s\") failed: %u\n", cand[k], name, (unsigned)r);
    }
    return -1;
}

static int midi_thread(void *arg)
{
    int loop = (int)(intptr_t)arg, first = 1;
    timeBeginPeriod(1);
    do {
        Uint64 fq = SDL_GetPerformanceFrequency();
        Uint64 t0 = SDL_GetPerformanceCounter() - (first ? 0 : (Uint64)g_loop_ms * fq / 1000); /* a loop starts at the song proper */
        int i = first ? 0 : g_loop_i;
        first = 0;
        SDL_LockMutex(g_mm_mx);
        for (int ch = 0; ch < 16; ch++) {
            g_chvol[ch] = 100;
            mm_send_vol(ch, 1);
        }
        SDL_UnlockMutex(g_mm_mx);
        while (!g_mquit) {
            uint32_t now = (uint32_t)((SDL_GetPerformanceCounter() - t0) * 1000 / fq);
            SDL_LockMutex(g_mm_mx);
            while (i < g_nev && g_ev[i].ms <= now) {
                const MEv *e = &g_ev[i++];
                if (e->sx_len)
                    mm_sysex(g_sx + e->sx_off, e->sx_len);
                else if ((e->msg & 0xF0) == 0xB0 && ((e->msg >> 8) & 0x7F) == 7) {
                    int ch = (int)(e->msg & 15);
                    g_chvol[ch] = (uint8_t)((e->msg >> 16) & 0x7F);
                    mm_send_vol(ch, 1);
                } else
                    mm_short(e->msg);
            }
            SDL_UnlockMutex(g_mm_mx);
            if (i >= g_nev && now >= g_song_ms)
                break;
            uint32_t next = i < g_nev ? g_ev[i].ms : g_song_ms;
            uint32_t wait = next > now ? next - now : 1;
            SDL_Delay(wait > 15 ? 15 : wait);
        }
        if (!g_mquit) { /* the song ended: let the last notes ring out for a moment, then silence before the loop restarts */
            SDL_LockMutex(g_mm_mx);
            mm_silence();
            SDL_UnlockMutex(g_mm_mx);
        }
    } while (loop && !g_mquit);
    if (!g_mquit)
        g_midi_playing = 0;
    timeEndPeriod(1);
    return 0;
}

static void midi_stop(void)
{
    if (!g_mm_mx)
        g_mm_mx = SDL_CreateMutex();
    if (g_mthr) {
        g_mquit = 1;
        SDL_WaitThread(g_mthr, NULL);
        g_mthr = NULL;
        g_mquit = 0;
    }
    if (g_hmo) {
        SDL_LockMutex(g_mm_mx);
        mm_silence();
        midiOutReset(g_hmo);
        SDL_UnlockMutex(g_mm_mx);
    }
    g_midi_playing = 0;
}

static int midi_play(int bgm_no, int loop)
{
    midi_stop(); /* creates the mutex */
    if (song_load(bgm_no) != 0)
        return -1;
    char rel[64];
    snprintf(rel, sizeof(rel), "MIDI/BGM%02d.MID", bgm_no);
    if (midi_open_device() != 0)
        return -1;
    g_midi_playing = 1;
    g_midi_loop = loop;
    g_mquit = 0;
    unsigned before = g_midi_sent;
    (void)before;
    g_mthr = SDL_CreateThread(midi_thread, "farland-midi", (void *)(intptr_t)loop);
    if (!g_mthr) {
        g_midi_playing = 0;
        return -1;
    }
    fprintf(stderr, "audio: MIDI %s (%d events, %u ms, device %d)\n", rel, g_nev, (unsigned)g_song_ms, g_hmo_id);
    return 0;
}

static void midi_shutdown(void)
{
    midi_stop();
    if (g_hmo) {
        midiOutClose(g_hmo);
        g_hmo = NULL;
    }
    song_free();
}

static void midi_tick(void) {}
#elif defined(FARLAND_USE_MIXER)
unsigned audio_midi_sent(void) { return 0; }
static Mix_Music *g_mus;
static uint8_t *g_mus_data;
static int g_mix_open;

static void midi_apply_volume(void)
{
    Mix_VolumeMusic((int)(g_bgmv * g_master * g_fade * MIX_MAX_VOLUME));
}

static void midi_stop(void)
{
    if (g_mus) {
        Mix_HaltMusic();
        Mix_FreeMusic(g_mus);
        g_mus = NULL;
    }
    free(g_mus_data);
    g_mus_data = NULL;
    g_midi_playing = 0;
}

static void midi_shutdown(void)
{
    midi_stop();
    if (g_mix_open) {
        Mix_CloseAudio();
        Mix_Quit();
        g_mix_open = 0;
    }
}

static int midi_play(int bgm_no, int loop)
{
    midi_stop();
    if (!g_mix_open) {
        Mix_Init(MIX_INIT_MID);
        if (Mix_OpenAudio(OUT_RATE, AUDIO_S16SYS, 2, 2048) != 0) {
            fprintf(stderr, "audio: SDL_mixer open failed: %s\n", Mix_GetError());
            return -1;
        }
        g_mix_open = 1;
    }
    char rel[64];
    size_t sz = 0;
    snprintf(rel, sizeof(rel), "MIDI/BGM%02d.MID", bgm_no); /* the song; midi\bgmNN_gs.mid is only the GS set-up file the exe plays first */
    uint8_t *d = res_load(rel, &sz);
    if (!d) {
        fprintf(stderr, "audio: no MIDI for bgm %d\n", bgm_no);
        return -1;
    }
    SDL_RWops *rw = SDL_RWFromConstMem(d, (int)sz);
    g_mus = rw ? Mix_LoadMUS_RW(rw, 1) : NULL;
    if (!g_mus) {
        fprintf(stderr, "audio: cannot load %s: %s\n", rel, Mix_GetError());
        free(d);
        return -1;
    }
    g_mus_data = d; /* must outlive the Mix_Music */
    midi_apply_volume();
    if (Mix_PlayMusic(g_mus, loop ? -1 : 1) != 0) {
        fprintf(stderr, "audio: cannot play %s: %s\n", rel, Mix_GetError());
        midi_stop();
        return -1;
    }
    g_midi_playing = 1;
    g_midi_loop = loop;
    fprintf(stderr, "audio: MIDI %s (SDL_mixer)\n", rel);
    return 0;
}

static void midi_tick(void)
{
    if (g_midi_playing && !Mix_PlayingMusic())
        midi_stop();
}
#else
unsigned audio_midi_sent(void) { return 0; }
static void midi_apply_volume(void) {}
static void midi_stop(void) { g_midi_playing = 0; }
static void midi_shutdown(void) {}
static int midi_play(int bgm_no, int loop)
{
    (void)loop;
    fprintf(stderr, "audio: MIDI playback not available in this build (bgm %d)\n", bgm_no);
    return -1;
}
static void midi_tick(void) {}
#endif

/* ---------- turbo: silent MIDI with the real song length, on the virtual clock ---------- */
static Uint32 g_vmidi_end, g_vmidi_len;

/* Standard MIDI File duration in ms (tempo map aware); 0 if unparsable. */
static Uint32 smf_duration_ms(const uint8_t *d, size_t sz)
{
    if (sz < 14 || memcmp(d, "MThd", 4))
        return 0;
    int ntrk = (d[10] << 8) | d[11];
    int div = (d[12] << 8) | d[13];
    if (div <= 0 || (div & 0x8000))
        return 0;
    enum { MAXT = 4096 };
    static uint32_t tt[MAXT], tv[MAXT]; /* tempo change tick / usec per quarter */
    int nt = 0;
    uint32_t endtick = 0;
    size_t p = 8 + be32(d + 4);
    for (int t = 0; t < ntrk && p + 8 <= sz; t++) {
        uint32_t len = be32(d + p + 4);
        const uint8_t *q = d + p + 8, *e = q + (p + 8 + len <= sz ? len : sz - p - 8);
        uint32_t tick = 0;
        int run = 0;
        while (q < e) {
            uint32_t dt = 0;
            while (q < e) {
                uint8_t b = *q++;
                dt = dt << 7 | (b & 0x7f);
                if (!(b & 0x80))
                    break;
            }
            tick += dt;
            if (q >= e)
                break;
            int st = *q;
            if (st & 0x80)
                q++;
            else
                st = run;
            if (st == 0xFF) {
                if (q + 1 > e)
                    break;
                int ty = *q++;
                uint32_t l = 0;
                while (q < e) {
                    uint8_t b = *q++;
                    l = l << 7 | (b & 0x7f);
                    if (!(b & 0x80))
                        break;
                }
                if (ty == 0x51 && l == 3 && q + 3 <= e && nt < MAXT) {
                    tt[nt] = tick;
                    tv[nt++] = (uint32_t)q[0] << 16 | q[1] << 8 | q[2];
                }
                q += l;
                if (ty == 0x2F)
                    break;
            } else if (st == 0xF0 || st == 0xF7) {
                uint32_t l = 0;
                while (q < e) {
                    uint8_t b = *q++;
                    l = l << 7 | (b & 0x7f);
                    if (!(b & 0x80))
                        break;
                }
                q += l;
            } else {
                run = st;
                q += ((st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0) ? 1 : 2;
            }
        }
        if (tick > endtick)
            endtick = tick;
        p += 8 + len;
    }
    /* integrate: sort tempo changes by tick (insertion sort; few entries) */
    for (int i = 1; i < nt; i++) {
        uint32_t a = tt[i], b = tv[i];
        int j = i - 1;
        for (; j >= 0 && tt[j] > a; j--) {
            tt[j + 1] = tt[j];
            tv[j + 1] = tv[j];
        }
        tt[j + 1] = a;
        tv[j + 1] = b;
    }
    double us = 0, cur = 500000;
    uint32_t last = 0;
    for (int i = 0; i < nt && tt[i] < endtick; i++) {
        us += (double)(tt[i] - last) * cur / div;
        last = tt[i];
        cur = tv[i];
    }
    us += (double)(endtick - last) * cur / div;
    return (Uint32)(us / 1000);
}

static int g_vmidi_rt; /* real time, no MIDI output (or no sound device): the silent song timer stands in for the music */

static int vmidi_play(int bgm_no, int loop)
{
    /* Turbo keeps the virtual clock of the regression digests: the song lasts as long as the set-up file (midi/bgmNN_gs.mid, ~1 s) used to,
     * the file this back end always played.  Real play (midi_play) now runs the whole song, as the CD back end does; the scene waits on
     * "BGM playing" (scenes.c bgm_busy) are the only logic that sees the difference, and event 0 of FS2 ends a different script step at its
     * time limit when turbo uses the real length (fs2_00 digest). */
    char rel[64];
    size_t sz = 0;
    uint8_t *d = NULL;
    if (!farland_virtual_time()) { /* the stand-in for real play: the song's own length (the scenes wait on it: scenes.c bgm_busy) */
        snprintf(rel, sizeof(rel), "MIDI/BGM%02d.MID", bgm_no);
        d = res_load(rel, &sz);
    }
    if (!d) {
        snprintf(rel, sizeof(rel), "MIDI/BGM%02d_GS.MID", bgm_no);
        d = res_load(rel, &sz);
    }
    if (!d) {
        snprintf(rel, sizeof(rel), "MIDI/BGM%02d.MID", bgm_no);
        d = res_load(rel, &sz);
    }
    if (!d) {
        fprintf(stderr, "audio: no MIDI for bgm %d\n", bgm_no);
        return -1;
    }
    g_vmidi_len = smf_duration_ms(d, sz);
    free(d);
    g_vmidi_end = farland_ticks() + g_vmidi_len;
    g_midi_playing = 1;
    g_midi_loop = loop;
    fprintf(stderr, "audio: MIDI %s\n", rel);
    return 0;
}

/* ---------- BGM ---------- */
static int g_bgm_no = -1, g_bgm_loop; /* the last BGM asked for, for audio_restart_bgm (device switch) */

int audio_play_bgm(int bgm_no, int loop)
{
    if (!g_inited)
        return -1;
    if (g_dl_on)
        dl_bgm(bgm_no);
    bgm_stop_impl();
    g_bgm_no = bgm_no;
    g_bgm_loop = loop;
    if (bgm_no < 0)
        return 0;
    int track = bgm_no + 2;
    if (g_bin && track <= g_ntracks && g_lba[track] >= 0 && g_tfile[track] && g_tlen[track] > 0) {
        SDL_LockMutex(g_lock);
        g_cd_track = track;
        g_cd_len = g_tlen[track];
        g_cd_sec = 0;
        g_cd_buf_n = g_cd_buf_i = 0;
        g_cd_loop = loop;
        g_cd_active = 1;
        SDL_UnlockMutex(g_lock);
        fprintf(stderr, "audio: CD track %d (%ld sectors)\n", track, g_cd_len);
        return 0;
    }
    if (farland_virtual_time())
        return vmidi_play(bgm_no, loop);
    if (!g_offline && midi_play(bgm_no, loop) == 0)
        return 0;
    /* no MIDI output (or no sound device): silent, but "BGM playing" lasts as long as the song, as with music */
    fprintf(stderr, "audio: BGM %d silent (no MIDI output), song length kept\n", bgm_no);
    if (vmidi_play(bgm_no, loop) != 0)
        return -1;
    g_vmidi_rt = 1;
    return 0;
}

int audio_restart_bgm(void)
{
    return g_bgm_no >= 0 ? audio_play_bgm(g_bgm_no, g_bgm_loop) : 0;
}

void audio_stop_bgm(void)
{
    if (g_dl_on)
        dl_bgm(-1);
    bgm_stop_impl();
}

static void bgm_stop_impl(void)
{
    if (!g_inited)
        return;
    SDL_LockMutex(g_lock);
    g_cd_active = 0;
    SDL_UnlockMutex(g_lock);
    midi_stop();
    g_vmidi_rt = 0;
    g_midi_playing = 0;
}

int audio_bgm_playing(void)
{
    return g_inited && (g_cd_active || g_midi_playing);
}

void audio_update(void)
{
    if (!g_inited)
        return;
    if (g_vmidi_rt && !g_offline) { /* real time, sound device but no MIDI output: only the song timer */
        Uint32 now = farland_ticks();
        if (g_midi_playing && now >= g_vmidi_end) {
            if (g_midi_loop && g_vmidi_len)
                g_vmidi_end = now + g_vmidi_len;
            else
                g_midi_playing = 0;
        }
        return;
    }
    if (farland_virtual_time() || g_offline) {
        /* no device: advance voice/sfx/CD by the virtual time elapsed since the last call, so "is it still
         * playing" waits last as long as in real time */
        static Uint32 last;
        static unsigned rem; /* leftover sample-ms */
        Uint32 now = farland_ticks();
        Uint32 ms = now - last;
        last = now;
        unsigned long long fr = (unsigned long long)ms * OUT_RATE + rem;
        rem = (unsigned)(fr % 1000);
        int frames = (int)(fr / 1000);
        static int16_t sink[1024 * 2];
        if (farland_vclock) {
            /* verification clock: the mixer moves in device-buffer chunks (SDL callback of 1024 frames), like the real run, so "has the wave
             * stopped" flips at a callback boundary, not at the exact sample (docs/testing/vclock.md) */
            static int pend = -1;
            if (pend < 0) {
                const char *e = getenv("FARLAND_VCLOCK_APHASE");
                pend = (e ? atoi(e) : AUDIO_VCLOCK_PHASE) % AUDIO_CB_FRAMES;
            }
            pend += frames;
            while (pend >= AUDIO_CB_FRAMES) {
                audio_render(sink, AUDIO_CB_FRAMES);
                pend -= AUDIO_CB_FRAMES;
            }
            frames = 0;
        }
        while (frames > 0) {
            int n = frames > 1024 ? 1024 : frames;
            audio_render(sink, n);
            frames -= n;
        }
        if (g_midi_playing && now >= g_vmidi_end) {
            if (g_midi_loop && g_vmidi_len)
                g_vmidi_end = now + g_vmidi_len;
            else
                g_midi_playing = 0;
        }
        return;
    }
    midi_tick();
}

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
void audio_set_master_volume(float v) { g_master = clamp01(v); if (g_midi_playing) midi_apply_volume(); }
void audio_set_bgm_volume(float v) { g_bgmv = clamp01(v); if (g_midi_playing) midi_apply_volume(); }
/* FS.EXE 0x42c74c: the MIDI back ends (MusicDevice 0/1) fade the volume; the CD-audio back end (2) ignores it. */
void audio_set_bgm_fade(float v) { g_fade = clamp01(v); if (g_midi_playing) midi_apply_volume(); }
void audio_set_voice_volume(float v) { g_voicev = clamp01(v); }
void audio_set_sfx_volume(float v) { g_sfxv = clamp01(v); }
