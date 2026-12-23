/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Hard-coded story picture sequences of FS.EXE: script op 0x34 STAFF_ROLL n (opening crawl, story visuals,
 * ending, staff roll). Reverse-engineered timelines, see docs/engine/scenes.md.
 *
 * Usage (the script runner waits while the scene plays):
 *   Scene *s = scene_open(game, n);           // game 1 / 2, n = operand of STAFF_ROLL
 *   each frame:  done = scene_draw(s, video_screen(), SDL_GetTicks() - t0);  video_present(256);
 *   scene_free(s);
 * The original does not allow skipping; scene_skip_to_end() lets the caller offer it.
 * Needs res_init(), text_init() (text crawls) and optionally audio_init() (BGM). */
#ifndef FARLAND_SCENES_H
#define FARLAND_SCENES_H

#include <SDL.h>

typedef struct Scene Scene;

/* n in 0..11 (group/sub table at FS.EXE 0x44f6d8). Returns NULL for a bad n or if DATA/GRPLIST.DAT is
 * missing. Pictures (BMP/<name>.BMP via video_load_bmp) are loaded lazily on first use. Starts the
 * scene's BGM (n = 0: BGM 0, n = 9: BGM 22) when audio is available. */
Scene *scene_open(int game, int n);

/* Advance the simulation to `elapsed_ms` since scene_open() and render the 640x480 frame into dst_argb
 * (32-bit ARGB, opaque black background). elapsed_ms may jump forward; going backwards restarts the
 * simulation from 0 (BGM is not restarted). Returns 1 once the sequence has finished (the frame
 * drawn is then the last one), else 0. dst_argb may be NULL to only advance. */
int scene_draw(Scene *s, SDL_Surface *dst_argb, Uint32 elapsed_ms);

/* Make scene_draw() report "finished" immediately (also stops the scene's BGM). */
void scene_skip_to_end(Scene *s);

/* The sequence number n the scene was opened with (state traces). */
int scene_number(const Scene *s);

void scene_free(Scene *s);

/* The g0 and g5 sequences wait for the BGM to finish (FS.EXE polls the MIDI player). When no audio device
 * plays it (headless tests) pretend the BGM lasts `ms` after it was started. Default 0. */
void scene_set_assumed_bgm_length(Scene *s, Uint32 ms);

#endif
