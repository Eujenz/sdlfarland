/* SPDX-License-Identifier: GPL-3.0-or-later */
/* V23: script WAVE loop (`WAVE "*name"`) against the audio mixer, offline (no device).  Checks what the original's DirectSound buffer does
 * (docs/verify/v23-audio-shadow-odds.md): a looping buffer plays on after its sample has ended, wraps seamlessly and goes silent as soon as it is
 * stopped; a one-shot ends with its sample.  Build (MSYS2 UCRT64):
 *   gcc -std=c99 -O1 -Wall -Isrc -include clock.h -o out/wave_loop_test.exe tests/wave_loop_test.c src/audio.c src/res.c src/clock.c $(pkg-config --cflags --libs sdl2) -lwinmm
 *   (-lwinmm only for the Windows MIDI back end)
 * Run: out/wave_loop_test.exe <FS2 data dir> (the folder that holds WAVE/).  Exit code 0 = all checks passed. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "res.h"

static int g_fail, g_pass;
#define CHECK(c, ...) do { if (c) g_pass++; else { g_fail++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define RATE 44100

/* render `ms` milliseconds; returns the RMS of the last 250 ms (or of all if shorter) in 16-bit units */
static double render(int ms)
{
    int frames = (int)((long long)ms * RATE / 1000);
    int16_t *buf = (int16_t *)calloc((size_t)frames * 2, sizeof(int16_t));
    audio_render(buf, frames);
    int tail = frames < RATE / 4 ? frames : RATE / 4;
    double acc = 0;
    for (int i = frames - tail; i < frames; i++)
        acc += (double)buf[2 * i] * buf[2 * i] + (double)buf[2 * i + 1] * buf[2 * i + 1];
    free(buf);
    return sqrt(acc / (2.0 * tail));
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "../gamedata/FS2";
    if (res_init(dir) != 0) {
        printf("cannot init data dir %s\n", dir);
        return 2;
    }
    audio_init_offline();
    audio_set_sfx_volume(1.f);
    audio_set_master_volume(1.f);

    /* RUMBLING.WAV is 3.62 s (FS2, the sample the scripts loop): the loop must still run at 9 s and 20 s, and fall silent after the stop */
    int h = audio_play_wave("WAVE/RUMBLING.WAV", 1, 0);
    CHECK(h > 0, "loop started (handle %d)", h);
    double r1 = render(1000);
    CHECK(r1 > 50, "loop audible at 1 s (rms %.0f)", r1);
    render(2000);
    CHECK(audio_wave_alive(h), "loop alive at 3 s (sample 3.62 s)");
    double r2 = render(1500); /* 4.5 s: past the end of the sample */
    CHECK(audio_wave_alive(h) && r2 > 50, "loop alive and audible at 4.5 s, after the sample ended (rms %.0f)", r2);
    render(4500);
    CHECK(audio_wave_alive(h), "loop alive at 9 s");
    render(11000);
    CHECK(audio_wave_alive(h), "loop alive at 20 s");
    audio_wave_stop(h);
    double r3 = render(300);
    CHECK(!audio_wave_alive(h) && r3 < 1, "stopped: not alive, silent (rms %.1f)", r3);

    /* a one-shot (RUN.WAV 1.50 s) ends with its sample */
    int o = audio_play_wave("WAVE/RUN.WAV", 0, 0);
    CHECK(o > 0, "one-shot started");
    render(1200);
    CHECK(audio_wave_alive(o), "one-shot alive at 1.2 s");
    render(500);
    CHECK(!audio_wave_alive(o), "one-shot over at 1.7 s");

    /* the loop seam: two periods of a loop are identical (the mixer wraps by sample index, no gap and no click) */
    int h2 = audio_play_wave("WAVE/RUMBLING.WAV", 1, 0);
    int per = (int)(3.6249433 * RATE);
    int frames = 3 * per;
    int16_t *buf = (int16_t *)calloc((size_t)frames * 2, sizeof(int16_t));
    audio_render(buf, frames);
    int cmp = per - 4000; /* leave slack around the wrap point (the period is 159862.2 output frames: a fraction of a frame shifts) */
    double e2 = 0, s2 = 0;
    for (int i = 0; i < cmp; i++) {
        double d = (double)buf[2 * i] - buf[2 * (i + per)];
        e2 += d * d;
        s2 += (double)buf[2 * i] * buf[2 * i];
    }
    double rel = sqrt(e2 / (s2 + 1));
    CHECK(rel < 0.05, "loop periodic: relative difference of one period to the next %.4f", rel);
    /* continuous: the largest step across the wrap (frame `per`) is not above the largest step inside the sample */
    int wrap = per, maxin = 0, maxwrap = 0;
    for (int i = 1000; i < wrap - 1000; i++) {
        int d = abs(buf[2 * i] - buf[2 * (i - 1)]);
        if (d > maxin) maxin = d;
    }
    for (int i = wrap - 10; i < wrap + 10; i++) {
        int d = abs(buf[2 * i] - buf[2 * (i - 1)]);
        if (d > maxwrap) maxwrap = d;
    }
    CHECK(maxwrap <= maxin + 200, "no click at the wrap (step %d, largest inside %d)", maxwrap, maxin);
    free(buf);
    audio_wave_stop(h2);

    /* V25: the script slot table releases a finished one-shot at the next 1 s timer tick (FS2 0x40e158), not when the sound ends.
     * RUN.WAV 1.50 s started at t = 0: the sound is over at 1.5 s, the slot is freed by the tick at 2.0 s. */
    uint32_t t = 100000;
    int ph = audio_play_wave("WAVE/RUN.WAV", 0, 0);
    int len = audio_wave_len_ms(ph);
    CHECK(len >= 1400 && len <= 1600, "RUN.WAV length %d ms", len);
    audio_wave_stop(ph);
    CHECK(audio_script_wave("run", t) == 0, "script one-shot: slot 0");
    render(1700);
    t += 1700; /* sound over, no tick yet */
    CHECK(audio_script_wave("run", t) == 1, "one-shot over at 1.7 s but its slot still held until the 2 s tick: next call takes slot 1");
    render(400);
    t += 400; /* 2.1 s: tick at 2.0 s freed slot 0 */
    CHECK(audio_script_wave("run", t) == 0, "slot 0 free after the 2 s tick: next call takes slot 0");
    CHECK(audio_script_wave("*rumbling", t) == 0, "a loop always takes slot 0 (replaces the running one-shot)");
    render(500);
    t += 500;
    CHECK(audio_script_wave("run", t) == 2, "slot 0 holds the loop, slot 1 a one-shot still playing: next one-shot takes slot 2");
    audio_script_wave("", t);
    CHECK(audio_script_wave("run", t) == 0, "WAVE \"\" freed slot 0: next one-shot takes it");
    audio_shutdown();
    printf("%d checks passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
