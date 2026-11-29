#include "game.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "text.h"
#include "video.h"

/* --- dialogue layout (see docs/script-semantics.md; values provisional) --- */
#define FACE_W 240
#define FACE_H 192
#define BOX_H 112
#define BOX_MARGIN 8

static int g_trace;

static void dlg_clear_page(Dialog *d)
{
    d->nlines = 0;
}

static void dlg_set_face(Dialog *d, int slot, int face_id, const char *letter)
{
    DlgSlot *s = &d->slot[slot];
    SDL_FreeSurface(s->face);
    s->face = NULL;
    s->face_id = face_id;
    s->letter = letter && letter[0] ? (char)toupper((unsigned char)letter[0]) : 0;
    d->active = slot;
    dlg_clear_page(d);
    if (face_id <= 0 || !s->letter || s->letter == '*')
        return;
    char path[64];
    snprintf(path, sizeof(path), "BMP/FACE%02d%c.BMP", face_id, s->letter);
    SDL_Surface *raw = video_load_bmp(path);
    if (!raw)
        return;
    int key = raw->format->BitsPerPixel == 8 ? ((const uint8_t *)raw->pixels)[0] : -1;
    s->face = video_to_argb(raw, key);
    SDL_FreeSurface(raw);
}

static void fill_rect_alpha(SDL_Surface *dst, SDL_Rect r, Uint32 argb)
{
    /* simple translucent fill (dst is ARGB8888) */
    Uint8 a = (Uint8)(argb >> 24), cr = (Uint8)(argb >> 16), cg = (Uint8)(argb >> 8), cb = (Uint8)argb;
    SDL_Rect c;
    SDL_Rect full = {0, 0, dst->w, dst->h};
    if (!SDL_IntersectRect(&r, &full, &c))
        return;
    for (int y = c.y; y < c.y + c.h; y++) {
        Uint32 *p = (Uint32 *)((Uint8 *)dst->pixels + y * dst->pitch) + c.x;
        for (int x = 0; x < c.w; x++) {
            Uint32 v = p[x];
            Uint8 r0 = (Uint8)(v >> 16), g0 = (Uint8)(v >> 8), b0 = (Uint8)v;
            r0 = (Uint8)((r0 * (255 - a) + cr * a) / 255);
            g0 = (Uint8)((g0 * (255 - a) + cg * a) / 255);
            b0 = (Uint8)((b0 * (255 - a) + cb * a) / 255);
            p[x] = 0xFF000000u | ((Uint32)r0 << 16) | ((Uint32)g0 << 8) | b0;
        }
    }
}

static void dlg_draw(const Dialog *d, SDL_Surface *dst)
{
    for (int slot = 0; slot < 2; slot++) {
        const DlgSlot *s = &d->slot[slot];
        int has_text = d->active == slot && d->nlines > 0;
        if (!s->face && !has_text && !(s->face_id > 0))
            continue;
        if (s->face_id <= 0 && !has_text)
            continue;
        /* top box: face on the left; bottom box: face on the right */
        SDL_Rect box;
        box.x = BOX_MARGIN;
        box.w = SCREEN_W - 2 * BOX_MARGIN;
        box.h = BOX_H;
        box.y = slot == 0 ? BOX_MARGIN : SCREEN_H - BOX_H - BOX_MARGIN;
        fill_rect_alpha(dst, box, 0xA0000820u);
        int text_x;
        if (s->face) {
            SDL_Rect src = {0, 0, s->face->w, s->face->h};
            SDL_Rect fd;
            if (slot == 0) {
                fd.x = box.x;
                fd.y = 0;
                text_x = box.x + 160;
            } else {
                fd.x = box.x + box.w - s->face->w;
                fd.y = SCREEN_H - s->face->h;
                text_x = box.x + 16;
            }
            SDL_BlitSurface(s->face, &src, dst, &fd);
        } else {
            text_x = box.x + 16;
        }
        if (!has_text)
            continue;
        TextStyle st = text_style_default();
        int lh = text_line_height(st.size) + 6;
        int y = box.y + 14;
        for (int k = 0; k < d->nlines; k++) {
            const uint8_t *t = (const uint8_t *)d->lines[k];
            text_draw(dst, text_x, y, t, (int)strlen(d->lines[k]), &st);
            y += lh;
        }
        if (d->speaker[0]) {
            TextStyle ss = text_style_default();
            ss.color = 0xFFD060;
            text_draw(dst, text_x, box.y - 4, (const uint8_t *)d->speaker, (int)strlen(d->speaker), &ss);
        }
    }
}

/* ------------------------------------------------------------------------ */

int game_init(Game *g, int game_no)
{
    memset(g, 0, sizeof(*g));
    g->game = game_no;
    g->brightness = 0;
    g->fade_target = 0;
    g->fade_speed = 8;
    g_trace = SDL_getenv("FARLAND_TRACE") != NULL;
    return 0;
}

void game_shutdown(Game *g)
{
    for (int k = 0; k < 2; k++)
        SDL_FreeSurface(g->dlg.slot[k].face);
    SDL_FreeSurface(g->picture);
    if (g->have_field)
        field_free(&g->field);
    script_free(g->script);
}

int game_run_event(Game *g, int no, const char *label)
{
    Script *s = script_load(no, g->game);
    if (!s) {
        fprintf(stderr, "game: cannot load event %d\n", no);
        return -1;
    }
    int pc = script_find_label(s, label);
    if (pc < 0) {
        fprintf(stderr, "game: event %d has no label '%s'\n", no, label);
        script_free(s);
        return -1;
    }
    script_free(g->script);
    g->script = s;
    g->event_no = no;
    g->pc = pc;
    g->sp = 0;
    g->wait = WAIT_NONE;
    g->finished = 0;
    return 0;
}

static int var_index(int32_t v)
{
    if (v >= 'a' && v <= 'z')
        return v - 'a';
    if (v >= 'A' && v <= 'Z')
        return v - 'A';
    if (v >= 0 && v < 26)
        return v;
    return -1;
}

static void jump(Game *g, const char *label)
{
    int pc = script_find_label(g->script, label);
    if (pc >= 0)
        g->pc = pc;
    else
        fprintf(stderr, "game: missing label %s\n", label);
}

static void ensure_field(Game *g)
{
    if (!g->have_field) {
        memset(&g->field, 0, sizeof(g->field));
        g->field.script_mode = 1;
    }
}

/* Execute instructions until one blocks. */
static void run(Game *g, Uint32 now)
{
    for (int guard = 0; guard < 10000 && g->wait == WAIT_NONE && !g->finished; guard++) {
        if (g->pc >= g->script->ninsts) {
            g->finished = 1;
            snprintf(g->status, sizeof(g->status), "end of file");
            return;
        }
        const Inst *in = &g->script->insts[g->pc++];
        const int32_t *a = in->args;
        Field *f = &g->field;
        if (g_trace)
            fprintf(stderr, "[%5u] %04x op %02x sub %d args %d %d %d %s\n", now, in->offset, in->op, in->sub,
                    in->nargs > 0 ? a[0] : 0, in->nargs > 1 ? a[1] : 0, in->nargs > 2 ? a[2] : 0,
                    in->nstrs ? in->strs[0] : "");
        switch (in->op) {
        case OP_WAIT:
            if (a[0] > 0 && !g->fast) {
                g->wait = WAIT_TIME;
                g->wait_until = now + (Uint32)a[0];
            }
            break;
        case OP_FADE_IN:
            g->fade_target = 256;
            g->fade_speed = a[0] > 0 ? a[0] : 256;
            if (a[0] <= 0)
                g->brightness = 256;
            break;
        case OP_FADE_OUT:
            g->fade_target = 0;
            g->fade_speed = a[0] > 0 ? a[0] : 256;
            if (a[0] <= 0)
                g->brightness = 0;
            break;
        case OP_WAIT_FX:
            if (g->brightness != g->fade_target && !g->fast)
                g->wait = WAIT_FX;
            else
                g->brightness = g->fade_target;
            break;
        case OP_FACE_TOP:
        case OP_FACE_BOTTOM: {
            int slot = in->op == OP_FACE_TOP ? 0 : 1;
            dlg_set_face(&g->dlg, slot, a[0], in->nstrs ? in->strs[0] : NULL);
            g->dlg.speaker[0] = 0;
            break;
        }
        case OP_SAY:
            if (g->dlg.nlines < DLG_MAX_LINES)
                g->dlg.lines[g->dlg.nlines++] = in->strs[0];
            break;
        case OP_HOURGLASS:
            g->wait = WAIT_CLICK;
            g->click_since = now;
            break;
        case OP_WAVE: {
            const char *w = in->strs[0];
            if (!w[0]) {
                audio_stop_voice();
                break;
            }
            int loop = w[0] == '*';
            char path[96];
            snprintf(path, sizeof(path), "WAVE/%s.WAV", loop ? w + 1 : w);
            for (char *p = path; *p; p++)
                if (*p == '\\')
                    *p = '/';
            if (strchr(w, '\\'))
                audio_play_voice(path);
            else
                audio_play_sfx(path);
            break;
        }
        case OP_BGM:
            if (a[0] < 0)
                audio_stop_bgm();
            else
                audio_play_bgm(a[0], 1);
            break;
        case OP_BGM_STOP:
            audio_stop_bgm();
            break;
        case OP_BGM_FADE:
            break; /* TODO fade */
        case OP_LOAD_MAP:
            ensure_field(g);
            if (!g->have_field) {
                if (field_load(f, a[0], -1) == 0)
                    g->have_field = 1;
            } else {
                field_load_map(f, a[0]);
            }
            break;
        case OP_LOAD_UNITS:
            if (g->have_field)
                field_load_units(f, a[0]);
            break;
        case OP_CLEAR_SCENE:
            if (g->have_field) {
                f->stage.nunits = 0;
            }
            break;
        case OP_SPAWN:
            if (g->have_field)
                field_spawn(f, in->strs[0], a[0], a[1], a[2]);
            break;
        case OP_PLACE: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u) {
                u->x = a[1];
                u->y = a[2];
                u->hidden = 0;
            }
            break;
        }
        case OP_TELEPORT: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u) {
                u->x = a[1];
                u->y = a[2];
                u->hidden = 0;
            }
            break;
        }
        case OP_REMOVE:
            if (g->have_field)
                field_remove(f, a[0]);
            break;
        case OP_ANIM: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u) {
                const char *nm = in->strs[0];
                int flags = APD_RUN;
                if (nm[0] == '*') {
                    nm++;
                    flags |= APD_LOOP;
                }
                char up[32];
                snprintf(up, sizeof(up), "%s", nm);
                for (char *p = up; *p; p++)
                    *p = (char)toupper((unsigned char)*p);
                /* "f.talk" style names carry their own prefix */
                if (up[0] && up[1] == '.' && (up[0] == 'F' || up[0] == 'B')) {
                    int fc = up[0] == 'B' ? (u->facing == 1 || u->facing == 0 ? 3 : u->facing) : u->facing;
                    (void)fc;
                    int ai = apd_find_anim(u->apd, up);
                    if (ai >= 0) {
                        int fl = (u->facing == 1 || u->facing == 2) ? APD_HFLIP : 0;
                        apd_play(&u->anim, u->apd, ai, flags | fl, now);
                        snprintf(u->anim_base, sizeof(u->anim_base), "%s", up + 2);
                    }
                } else {
                    unit_play(u, up, flags, now);
                }
            }
            break;
        }
        case OP_PATH: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u)
                unit_start_path(u, in->strs[0], in->strs[1], now);
            break;
        }
        case OP_WAIT_UNIT: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u && unit_busy(u)) {
                g->wait = WAIT_UNIT;
                g->wait_unit = a[0];
            }
            break;
        }
        case OP_FACING: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u)
                unit_set_facing(u, a[1], now);
            break;
        }
        case OP_SET_VARIANT: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u && in->nstrs)
                unit_set_variant(f, u, in->strs[0][0], now);
            break;
        }
        case OP_SCROLL_TILE:
            if (g->have_field)
                field_center_on(f, a[0], a[1]);
            break;
        case OP_SCROLL_UNIT: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            if (u)
                field_center_on(f, u->x, u->y);
            break;
        }
        case OP_CAM_PAN:
            g->pan_dx = a[0];
            g->pan_dy = a[1];
            g->pan_ticks = (a[0] || a[1]) ? -1 : 0; /* until stopped */
            g->pan_last = now;
            break;
        case OP_WAIT_PAN:
            break;
        case OP_COPY_POS: {
            Unit *u = g->have_field ? field_unit(f, a[0]) : NULL;
            Unit *v = g->have_field ? field_unit(f, a[1]) : NULL;
            if (u && v) {
                u->x = v->x;
                u->y = v->y;
            }
            break;
        }
        case OP_GOTO:
            jump(g, in->strs[0]);
            break;
        case OP_CALL:
            if (g->sp < 8)
                g->stack[g->sp++] = g->pc;
            jump(g, in->strs[0]);
            break;
        case OP_RETURN:
            if (g->sp > 0)
                g->pc = g->stack[--g->sp];
            break;
        case OP_IF_EQ:
            if (g->flag_eq == (a[0] != 0))
                jump(g, in->strs[0]);
            break;
        case OP_IF_LT:
            if (g->flag_lt == (a[0] != 0))
                jump(g, in->strs[0]);
            break;
        case OP_VAR_SET:
        case OP_VAR_ADD:
        case OP_VAR_SUB:
        case OP_VAR_CMP: {
            int vi = var_index(a[0]);
            if (vi < 0)
                break;
            int val = a[1];
            if (in->op == OP_VAR_SET)
                g->vars[vi] = (int16_t)val;
            else if (in->op == OP_VAR_ADD)
                g->vars[vi] = (int16_t)(g->vars[vi] + val);
            else if (in->op == OP_VAR_SUB)
                g->vars[vi] = (int16_t)(g->vars[vi] - val);
            else {
                g->flag_eq = g->vars[vi] == val;
                g->flag_lt = g->vars[vi] < val;
            }
            break;
        }
        case OP_VARS_CLEAR:
            memset(g->vars, 0, sizeof(g->vars));
            break;
        case OP_PICTURE: {
            SDL_FreeSurface(g->picture);
            g->picture = NULL;
            char path[64];
            snprintf(path, sizeof(path), "BMP/%s.BMP", in->strs[0]);
            SDL_Surface *raw = video_load_bmp(path);
            if (raw) {
                g->picture = video_to_argb(raw, -1);
                SDL_SetSurfaceBlendMode(g->picture, SDL_BLENDMODE_NONE);
                SDL_FreeSurface(raw);
            }
            break;
        }
        case OP_PICTURE_END:
            SDL_FreeSurface(g->picture);
            g->picture = NULL;
            break;
        case OP_FS2_SPEAKER:
            snprintf(g->dlg.speaker, sizeof(g->dlg.speaker), "%s", in->strs[0]);
            break;
        case OP_PLAYER_PHASE:
            g->finished = 1;
            snprintf(g->status, sizeof(g->status), "PLAYER_PHASE (battle starts)");
            return;
        case OP_END:
        case OP_END24:
            if (g->sp > 0) {
                g->pc = g->stack[--g->sp];
                break;
            }
            g->finished = 1;
            snprintf(g->status, sizeof(g->status), "END");
            return;
        default:
            /* SYS, FIELD_UI, NOP, sprite offsets, etc.: not needed yet */
            break;
        }
    }
}

void game_click(Game *g)
{
    if (g->wait == WAIT_CLICK) {
        g->wait = WAIT_NONE;
        dlg_clear_page(&g->dlg);
    }
}

void game_update(Game *g, Uint32 now)
{
    /* fade: speed per 10 ms */
    static Uint32 last;
    if (!last)
        last = now;
    Uint32 dt = now - last;
    last = now;
    int steps = (int)(dt / 10) + 1;
    for (int k = 0; k < steps; k++) {
        if (g->brightness < g->fade_target)
            g->brightness = SDL_min(g->fade_target, g->brightness + g->fade_speed);
        else if (g->brightness > g->fade_target)
            g->brightness = SDL_max(g->fade_target, g->brightness - g->fade_speed);
    }
    if (g->pan_ticks && g->have_field) {
        while (now - g->pan_last >= 16) {
            g->field.scroll_x += g->pan_dx;
            g->field.scroll_y += g->pan_dy;
            g->pan_last += 16;
        }
        map_clamp_scroll(g->field.map, &g->field.scroll_x, &g->field.scroll_y);
    }
    if (g->have_field)
        field_update(&g->field, now);

    switch (g->wait) {
    case WAIT_TIME:
        if ((Sint32)(now - g->wait_until) >= 0)
            g->wait = WAIT_NONE;
        break;
    case WAIT_FX:
        if (g->brightness == g->fade_target)
            g->wait = WAIT_NONE;
        break;
    case WAIT_UNIT: {
        Unit *u = g->have_field ? field_unit(&g->field, g->wait_unit) : NULL;
        if (!u || !unit_busy(u))
            g->wait = WAIT_NONE;
        break;
    }
    case WAIT_CLICK:
        if (g->autoplay && now - g->click_since > (Uint32)(audio_voice_playing() ? 3000 : 700))
            game_click(g);
        break;
    default:
        break;
    }
    if (g->script && !g->finished)
        run(g, now);
}

void game_draw(Game *g, SDL_Surface *dst, Uint32 now)
{
    SDL_FillRect(dst, NULL, 0xFF000000);
    if (g->picture) {
        SDL_Rect d = {(SCREEN_W - g->picture->w) / 2, (SCREEN_H - g->picture->h) / 2, 0, 0};
        SDL_BlitSurface(g->picture, NULL, dst, &d);
    } else if (g->have_field) {
        field_draw(&g->field, dst, now);
    }
    dlg_draw(&g->dlg, dst);
}
