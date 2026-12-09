/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Audio module: software mixer (44.1 kHz stereo S16) for voice, SFX and
 * CD-DA BGM streamed from a CUE/BIN image, with a native MIDI fallback
 * (Windows winmm MCI sequencer, or SDL2_mixer when built with
 * -DFARLAND_AUDIO=mixer / non-Windows; silent stub otherwise).
 *
 * Link: SDL2; on Windows MCI builds also -lwinmm; mixer builds SDL2_mixer.
 * Call audio_update() once per frame (drives MIDI looping; cheap). */
#ifndef FARLAND_AUDIO_H
#define FARLAND_AUDIO_H

#include <stdint.h>

/* Open the SDL audio device. Returns 0 on success.
 * Requires res_init() to have been called for WAV/MIDI loading. */
int  audio_init(void);
/* Same mixer without any device/MIDI: output is pulled via audio_render().
 * Used for headless verification. */
int  audio_init_offline(void);
void audio_shutdown(void);

/* Pull `frames` stereo S16 frames (interleaved) from the mixer.
 * Called by the SDL callback; also usable directly in offline mode. */
void audio_render(int16_t *out, int frames);

void audio_update(void);

/* Voice: one current channel; a new voice starts under the unfinished old one (it plays on, as in the exe). relpath is
 * relative to the game dir, e.g. "WAVE/stage01/1-001.WAV". Returns 0 on success. */
int  audio_play_voice(const char *relpath);
int  audio_voice_playing(void);
/* the spell effect's own wave buffer (battle): an effect lasts until it has finished (V17) */
int  audio_play_spell(const char *relpath);
int  audio_play_spell_att(const char *relpath, int att_cdb); /* the same after SetVolume(-att_cdb) (FS1 spell 19 patterns 1 / 12 / 24: 1200) */
int  audio_spell_playing(void);
void audio_stop_spell(void);

/* Script WAVE with a handle (> 0, -1 on error): loop = `*name` flag, voice = name with a path (voice channel, interrupts the old voice). */
int  audio_play_wave(const char *relpath, int loop, int voice);
int  audio_wave_alive(int handle);
void audio_wave_stop(int handle);
int  audio_wave_len_ms(int handle);
/* the script WAVE op with the exe's 16-slot table and its 1 s release ticks (audio.c); returns the slot used or -1 */
int  audio_script_wave(const char *name, uint32_t now_ms);

/* SFX: a few overlapping channels (oldest is stolen when full). */
int  audio_play_sfx(const char *relpath);
int  audio_play_buffer(const char *relpath, int key, int att_cdb); /* a preloaded buffer started by handle: restarts if still playing */
int  audio_play_sfx_att(const char *relpath, int att_cdb); /* PlayWave's volume argument: quieter by att_cdb / 100 dB (DirectSound SetVolume) */
/* The "(n)" sound events of the APD scripts: plays WAVE/BATTLEnn.WAV on the buffer of that number (a number that is still playing restarts). */
void audio_play_battle_se(int n);
/* Number of sounds started so far (voice, SFX, spell, script wave): a probe for tests; FARLAND_AUDIO_TRACE=1 also logs each one. */
unsigned audio_play_count(void);
/* Looping ambience (one channel; NULL stops it): FS2 map 21 plays WAVE/SPECTATE.WAV for as long as the map is loaded. */
int  audio_play_loop(const char *relpath, int att_cdb); /* quieter by att_cdb / 100 dB (FS1 map 19: 2000 = -20 dB, GetVolume - 2000 at 0x4198b1) */

/* CD image: parse CUE and stream the BIN from disk. NULL clears it.
 * Returns 0 on success. */
int  audio_set_cd_image(const char *cue_path);
int  audio_cd_device(void); /* 1 = a CD image is loaded (the exe's MusicDevice 2: no BGM fade ramp at all) */

/* BGM: with a CD image -> CD track bgm_no+2; else MIDI MIDI/BGMnn_GS.MID
 * (falls back to BGMnn.MID). bgm_no < 0 stops. Returns 0 on success. */
int  audio_play_bgm(int bgm_no, int loop);
void audio_stop_bgm(void);
/* Start the last BGM asked for again from its start (after a music device switch). */
int  audio_restart_bgm(void);
/* MIDI messages sent to the synth so far by the Windows back end (0 elsewhere): a probe for tests. */
unsigned audio_midi_sent(void);
int  audio_bgm_playing(void);

/* Volumes 0.0 .. 1.0 (master applies to everything incl. MIDI). */
void audio_set_master_volume(float v);
void audio_set_bgm_volume(float v);
/* Script BGM fade level 0..1 (op 0F), multiplied into the MIDI volume only (the original's CD back end has no fade). */
void audio_set_bgm_fade(float v);
void audio_set_voice_volume(float v);
void audio_set_sfx_volume(float v);

#endif
