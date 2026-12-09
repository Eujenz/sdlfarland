/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Manual probe: play one BGM through the real audio back end for a few seconds so an outside meter can measure it
 * (tools/audio_loopback.c with this process's pid).  Prints "PID <n>" first.
 *   gcc -std=c99 -O1 -Wall -Isrc -include clock.h -o out/midi_probe.exe tests/midi_probe.c src/audio.c src/res.c src/clock.c \
 *       $(pkg-config --cflags --libs sdl2) -lwinmm
 *   out/midi_probe.exe <game dir> <bgm no> <seconds> [bgm volume 0..100] [cue file: play the CD track instead of MIDI]
 * Exit code 0 when the back end started the song (audio_bgm_playing() was true right after the call). */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "audio.h"
#include "res.h"

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: midi_probe <game dir> <bgm no> <seconds> [bgm volume] [cue file]\n");
        return 2;
    }
    if (res_init(argv[1]) != 0)
        return 2;
    SDL_Init(SDL_INIT_AUDIO | SDL_INIT_TIMER);
    if (audio_init() != 0)
        return 2;
    audio_set_master_volume(1.f);
    audio_set_bgm_volume(argc > 4 ? (float)atoi(argv[4]) / 100.f : 0.5f);
#ifdef _WIN32
    printf("PID %lu\n", (unsigned long)GetCurrentProcessId());
#endif
    fflush(stdout);
    if (argc > 5 && audio_set_cd_image(argv[5]) != 0)
        return 3;
    int r = audio_play_bgm(atoi(argv[2]), 1);
    int playing = audio_bgm_playing();
    printf("play_bgm=%d playing=%d\n", r, playing);
    fflush(stdout);
    Uint32 end = SDL_GetTicks() + (Uint32)atoi(argv[3]) * 1000u;
    while ((Sint32)(SDL_GetTicks() - end) < 0) {
        audio_update();
        SDL_Delay(20);
    }
    audio_stop_bgm();
    audio_shutdown();
    return r == 0 && playing ? 0 : 1;
}
