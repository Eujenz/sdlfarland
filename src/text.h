/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Text rendering: game bytes (Big5 with Shift-JIS contamination) -> Unicode -> TTF glyphs
 * drawn onto a 32-bit ARGB SDL_Surface. Original: GDI TextOutA, bold Big5 face, 640x480.
 *
 * Inline codes in game text (docs/engine/engine-exe.md section 6): "[Snn]" = font size nn px (0 -> 16),
 * "[Cnn]" = colour index nn (0 -> 30). Any other "[X123]" / "[123]" group is consumed and ignored. */
#ifndef FARLAND_TEXT_H
#define FARLAND_TEXT_H

#include <SDL.h>
#include <stdint.h>

typedef enum { TEXT_PLAIN = 0, TEXT_SHADOW = 1, TEXT_OUTLINE = 2 } TextEffect; /* engine styles 1, 2 */

typedef struct {
    int size;               /* pixel size, default 16 */
    uint32_t color;         /* 0xRRGGBB fill colour (a [Cnn] code overrides it) */
    TextEffect effect;
    uint32_t effect_color;  /* shadow / outline colour, 0xRRGGBB */
    int spacing;            /* extra pixels added after every glyph */
    int ui;                 /* 1 = the Win95 UI face (PMingLiU, embedded bitmaps; see text_init_ui), 2 = its fixed-pitch
                               sibling MingLiU (FS2's dialogs), 0 = the game font */
    int italic;             /* 1 = synthetic italic (SDL_ttf TTF_STYLE_ITALIC) */
} TextStyle;

/* white, 16px, black shadow */
TextStyle text_style_default(void);

/* Returns 0 on success, -1 if no font could be opened (see SDL_GetError()). Initialises SDL_ttf.
 * font_path: explicit file (or NULL); then env FARLAND_FONT; then the built-in search list. */
int  text_init(const char *font_path_or_NULL);
void text_shutdown(void);
/* The UI face used by styles with .ui = 1: spec "auto" (Windows: C:/Windows/Fonts/mingliu.ttc, face PMingLiU), "off" (use the
 * game font), or a TTF/TTC path. Never bundled; when nothing is found the game font is used. Returns 1 if a UI face is active. */
int  text_init_ui(const char *spec);
int  text_line_height_ui(int size, int ui);

/* Game bytes -> Unicode codepoints (BMP only). Per character: ASCII, else try Big5 pair, then
 * Shift-JIS pair, else a lone half-width katakana byte (A1..DF), else U+FFFD. Inline codes are
 * copied verbatim as ASCII. Returns the number of codepoints written (<= cap). */

/* Script text as the original's dialogue font shows it (GDI TextOutA, CHINESEBIG5 charset on a code page 950 system): a
 * double-byte pair that is not Big5 (the Shift-JIS leftovers of the Japanese script, e.g. FS2 event01's speaker
 * `廚師` + Shift-JIS `ック`, or the `」` + Shift-JIS `」` line ends) has no glyph there and is a blank full-width cell, so it
 * becomes the Big5 ideographic space A1 40 (same byte length); a lead byte cut off by the string end draws nothing and
 * is dropped.  In place; NUL-terminated. */
void text_cp950_blank(char *s);
/* The same for every string of a loaded ITEMCOM / MAGICCOM / RACECOM file (u32 offset table padded to 0x400, NUL-terminated strings):
 * FS2 items 75 (魔杖) and 163 (長壽藥) end in Shift-JIS leftovers. */
void text_cp950_blank_com(uint8_t *p, size_t n);

/* Colour index of "[Cnn]" -> 0xRRGGBB. The palette mapping is UNKNOWN (the engine uses a
 * 256-colour DirectDraw palette index); the table is a GUESS: 30 = white, 205 = gold, rest white.
 * Override entries with text_set_palette_color(). */
uint32_t text_palette_color(int idx);
void     text_set_palette_color(int idx, uint32_t rgb);

/* Port option hero_leon (FS1): text_draw shows the name 雷龍 as 里昂. Only what is drawn changes, never the game data or a save. */
void text_set_hero_leon(int on);

/* Draw at (x,y) = top-left of the line box. Returns the advance in pixels (total width). */
int  text_draw(SDL_Surface *dst_argb, int x, int y, const uint8_t *game_text, int len,
               const TextStyle *style);
/* Width of one line of text in pixels (no wrapping, '\n' ignored); *out_h (optional) = line height. */
int  text_measure(const uint8_t *game_text, int len, const TextStyle *style, int *out_h);

typedef struct {
    int start, len;         /* byte range in game_text (codes inside are kept) */
    int width;              /* pixel width of the line */
    TextStyle style;        /* style in force at the start of the line (after earlier codes) */
} TextLine;

/* Word-wrap for max_width pixels. Breaks between any two characters (CJK), also on '\n' (0x0A);
 * a line never starts with closing punctuation or ends with opening punctuation (the char moves
 * over; a single overlong char may overflow). Returns line count (<= max_lines). Draw each line
 * with text_draw(.., game_text + l.start, l.len, &l.style). */
int  text_wrap(const uint8_t *game_text, int len, int max_width, const TextStyle *style,
               TextLine *lines, int max_lines);

/* Description texts: move a 。 ， 、 that starts a hard line to the end of the previous line (README, intentional differences); see text.c.
 * In place, same length, '\r' already removed.  Returns the marks moved; *skipped (optional) counts those left because the line would overflow. */
int  text_fix_leading_punct(char *buf, int len, const TextStyle *style, int max_width, int *skipped);

/* Description texts: copy s to dst with its own hard line breaks joined, so that the text fills the width of its box (README, intentional
 * differences); see text.c.  keep_info: the lines 「…可以裝備。」 and 「攻擊力＋5點」 of the items stay lines of their own. */
void text_flow_desc(char *dst, int cap, const char *s, int keep_info);


/* Audit hooks (tests/glyph_audit.c): one character as text_draw / text_wrap see it. */
/* Decode the character at s[i] (game bytes); returns the bytes consumed (1 or 2), *cp = the Unicode code point (U+FFFD: no mapping). */
int  text_decode_char(const uint8_t *s, int i, int len, uint32_t *cp);
typedef struct {
    int provided;           /* 1 = some face draws it (a blank by design, U+0020 / U+3000, counts as provided) */
    int adv;                /* advance in px, as used for wrapping and drawing (spacing excluded) */
    int w, h, ox, oy;       /* the glyph mask: size and offset from the pen position / line top */
    int ink;                /* pixels with alpha > 0 */
    const uint8_t *alpha;   /* w * h mask, NULL when blank; valid until the next probe */
} GlyphProbe;
void text_glyph_probe(int ui, int size, uint32_t cp, GlyphProbe *out);

#endif
