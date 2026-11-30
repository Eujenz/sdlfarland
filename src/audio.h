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

/* Voice: single channel, a new voice replaces the old one. relpath is
 * relative to the game dir, e.g. "WAVE/stage01/1-001.WAV". Returns 0 on success. */
int  audio_play_voice(const char *relpath);
void audio_stop_voice(void);
int  audio_voice_playing(void);

/* SFX: a few overlapping channels (oldest is stolen when full). */
int  audio_play_sfx(const char *relpath);

/* CD image: parse CUE and stream the BIN from disk. NULL clears it.
 * Returns 0 on success. */
int  audio_set_cd_image(const char *cue_path);
int  audio_cd_track_count(void);                 /* tracks in CUE, 0 if none */
/* LBA (sector) of INDEX 01 of 1-based track, -1 if absent. Offset in BIN = lba*2352. */
int  audio_cd_track_lba(int track);
/* Current stream position of CD BGM in sectors from track start, -1 if idle. */
int  audio_cd_position(void);

/* BGM: with a CD image -> CD track bgm_no+2; else MIDI MIDI/BGMnn_GS.MID
 * (falls back to BGMnn.MID). bgm_no < 0 stops. Returns 0 on success. */
int  audio_play_bgm(int bgm_no, int loop);
void audio_stop_bgm(void);
int  audio_bgm_playing(void);

/* Volumes 0.0 .. 1.0 (master applies to everything incl. MIDI). */
void audio_set_master_volume(float v);
void audio_set_bgm_volume(float v);
/* Script BGM fade level 0..1 (op 0F), multiplied into the MIDI volume only (the original's CD back end has no fade). */
void audio_set_bgm_fade(float v);
void audio_set_voice_volume(float v);
void audio_set_sfx_volume(float v);

#endif
