/* Audio module demo / headless check.
 *
 * Build (MSYS2 UCRT64, from port/):
 *   gcc -std=c99 -Wall -Wextra -Isrc $(pkg-config --cflags sdl2) tests/audio_demo.c src/audio.c src/res.c -o out/audio_demo.exe $(pkg-config --libs sdl2) -lwinmm
 * (on non-Windows drop -lwinmm)
 *
 * Run:
 *   audio_demo <game_dir> <cue_or_"-"> [--dump out/audio_demo.wav]
 * Live: voice WAVE/stage01/1-001.WAV, then CD BGM 1 (track 3), then MIDI BGM 1
 * fallback (CD image detached). With --dump the mixer is rendered offline
 * (voice, then CD bgm 1; MIDI is device-only and skipped) to a 44.1k/16/stereo WAV.
 */
#define SDL_MAIN_HANDLED
#include "audio.h"
#include "res.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOICE "WAVE/stage01/1-001.WAV"
#define BGM_SECONDS 5

static void put32(FILE *f, uint32_t v) { fputc(v & 255, f); fputc(v >> 8 & 255, f); fputc(v >> 16 & 255, f); fputc(v >> 24, f); }
static void put16(FILE *f, unsigned v) { fputc(v & 255, f); fputc(v >> 8 & 255, f); }

static int dump(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return 1;
    }
    fwrite("RIFF", 1, 4, f); put32(f, 0); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, 44100); put32(f, 44100 * 4); put16(f, 4); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, 0);

    static int16_t buf[4096 * 2];
    uint64_t total = 0;

    if (audio_play_voice(VOICE) != 0)
        return 1;
    while (audio_voice_playing()) {
        audio_render(buf, 4096);
        fwrite(buf, 4, 4096, f);
        total += 4096;
    }
    /* 0.5 s of silence between phases */
    memset(buf, 0, sizeof(buf));
    for (int i = 0; i < 44100 / 2 / 4096 + 1; i++) {
        fwrite(buf, 4, 4096, f);
        total += 4096;
    }
    uint64_t cd_start = total;
    int rc = audio_play_bgm(1, 1);
    printf("cd_start_frame=%llu bgm_rc=%d track_lba=%d\n", (unsigned long long)cd_start, rc, audio_cd_track_lba(3));
    for (int i = 0; i < BGM_SECONDS * 44100 / 4096; i++) {
        audio_render(buf, 4096);
        fwrite(buf, 4, 4096, f);
        total += 4096;
    }
    printf("cd_pos_sectors=%d total_frames=%llu\n", audio_cd_position(), (unsigned long long)total);
    uint32_t bytes = (uint32_t)(total * 4);
    fseek(f, 4, SEEK_SET);
    put32(f, 36 + bytes);
    fseek(f, 40, SEEK_SET);
    put32(f, bytes);
    fclose(f);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <game_dir> <cue|-> [--dump out.wav]\n", argv[0]);
        return 2;
    }
    const char *dumpf = (argc >= 5 && !strcmp(argv[3], "--dump")) ? argv[4] : NULL;
    if (res_init(argv[1]) != 0)
        return 2;
    if ((dumpf ? audio_init_offline() : audio_init()) != 0)
        return 1;
    int have_cd = strcmp(argv[2], "-") != 0 && audio_set_cd_image(argv[2]) == 0;
    printf("cd tracks=%d\n", have_cd ? audio_cd_track_count() : 0);
    if (!have_cd && dumpf) {
        audio_shutdown();
        return 1;
    }
    if (dumpf) {
        int rc = dump(dumpf);
        audio_shutdown();
        return rc;
    }

    printf("voice %s\n", VOICE);
    if (audio_play_voice(VOICE) == 0)
        while (audio_voice_playing())
            SDL_Delay(20);
    if (have_cd) {
        printf("CD bgm 1 (track 3) for %d s\n", BGM_SECONDS);
        audio_play_bgm(1, 1);
        for (int i = 0; i < BGM_SECONDS * 50; i++) {
            audio_update();
            SDL_Delay(20);
        }
        audio_stop_bgm();
        audio_set_cd_image(NULL);
    }
    printf("MIDI bgm 1 for %d s\n", BGM_SECONDS);
    audio_play_bgm(1, 1);
    for (int i = 0; i < BGM_SECONDS * 50; i++) {
        audio_update();
        SDL_Delay(20);
    }
    audio_stop_bgm();
    audio_shutdown();
    return 0;
}
