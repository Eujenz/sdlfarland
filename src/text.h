/* Text rendering: game bytes (Big5 with Shift-JIS contamination) -> Unicode -> TTF glyphs
 * drawn onto a 32-bit ARGB SDL_Surface. Original: GDI TextOutA, bold Big5 face, 640x480.
 *
 * Inline codes in game text (docs/engine-exe.md section 6): "[Snn]" = font size nn px (0 -> 16),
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
    int ui;                 /* 1 = the Win95 UI face (PMingLiU, embedded bitmaps; see text_init_ui), 0 = the game font */
} TextStyle;

/* white, 16px, black shadow */
TextStyle text_style_default(void);

/* Returns 0 on success, -1 if no font could be opened (see SDL_GetError()). Initialises SDL_ttf.
 * font_path: explicit file (or NULL); then env FARLAND_FONT; then the built-in search list. */
int  text_init(const char *font_path_or_NULL);
void text_shutdown(void);
const char *text_font_path(void); /* the font actually loaded */
/* The UI face used by styles with .ui = 1: spec "auto" (Windows: C:/Windows/Fonts/mingliu.ttc, face PMingLiU), "off" (use the
 * game font), or a TTF/TTC path. Never bundled; when nothing is found the game font is used. Returns 1 if a UI face is active. */
int  text_init_ui(const char *spec);
const char *text_ui_font_path(void); /* "" when the game font stands in */
int  text_line_height_ui(int size, int ui);

/* Game bytes -> Unicode codepoints (BMP only). Per character: ASCII, else try Big5 pair, then
 * Shift-JIS pair, else a lone half-width katakana byte (A1..DF), else U+FFFD. Inline codes are
 * copied verbatim as ASCII. Returns the number of codepoints written (<= cap). */
int  text_decode_game(const uint8_t *s, int len, uint32_t *out, int cap);

/* Colour index of "[Cnn]" -> 0xRRGGBB. The palette mapping is UNKNOWN (the engine uses a
 * 256-colour DirectDraw palette index); the table is a GUESS: 30 = white, 205 = gold, rest white.
 * Override entries with text_set_palette_color(). */
uint32_t text_palette_color(int idx);
void     text_set_palette_color(int idx, uint32_t rgb);

/* Draw at (x,y) = top-left of the line box. Returns the advance in pixels (total width). */
int  text_draw(SDL_Surface *dst_argb, int x, int y, const uint8_t *game_text, int len,
               const TextStyle *style);
/* Width of one line of text in pixels (no wrapping, '\n' ignored); *out_h (optional) = line height. */
int  text_measure(const uint8_t *game_text, int len, const TextStyle *style, int *out_h);
int  text_line_height(int size);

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

#endif
