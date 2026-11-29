#include "map.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"
#include "video.h"

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

/* The colour key of a map sheet is not stored anywhere in the map; vote on the
 * palette index found at the corners of every rect cut from that sheet. */
static int guess_sheet_key(const Map *m, int sheet, SDL_Surface *s)
{
    int votes[256] = {0};
    const uint8_t *px = s->pixels;
    for (int c = 0; c < m->ncells; c++) {
        const MapCell *cell = &m->cells[c];
        for (int p = 0; p < cell->nparts; p++) {
            const MapPart *pt = &cell->parts[p];
            if (pt->sheet != sheet || pt->x1 <= pt->x0 || pt->y1 <= pt->y0)
                continue;
            int xs[2] = {pt->x0, pt->x1 - 1}, ys[2] = {pt->y0, pt->y1 - 1};
            for (int a = 0; a < 2; a++)
                for (int b = 0; b < 2; b++)
                    if (xs[a] < s->w && ys[b] < s->h)
                        votes[px[ys[b] * s->pitch + xs[a]]]++;
        }
    }
    int best = -1, bestv = 0;
    for (int k = 0; k < 256; k++)
        if (votes[k] > bestv) {
            bestv = votes[k];
            best = k;
        }
    return best;
}

Map *map_load(int map_no)
{
    char path[64];
    snprintf(path, sizeof(path), "MAP/STAGE%02d.MAP", map_no);
    size_t sz = 0;
    uint8_t *buf = res_load(path, &sz);
    if (!buf)
        return NULL;
    Map *m = calloc(1, sizeof(*m));
    if (!m || sz < 0x40 || memcmp(buf, "FM2", 4) != 0)
        goto fail;
    m->w = rd32(buf + 4);
    m->h = rd32(buf + 8);
    m->nsheets = rd32(buf + 0xC);
    for (int k = 0; k < 8; k++)
        m->hdr[k] = rd32(buf + 0x20 + 4 * k);
    if (m->w <= 0 || m->h <= 0 || m->w > 512 || m->h > 512 || m->nsheets < 0 || m->nsheets > MAP_MAX_SHEETS)
        goto fail;

    m->ncells = m->w * m->h + (m->w - 1) * (m->h - 1);
    size_t tbl = 0x40 + 16 * (size_t)m->nsheets;
    if (tbl + 4 * (size_t)m->ncells > sz)
        goto fail;

    /* count parts first */
    size_t total_parts = 0;
    for (int c = 0; c < m->ncells; c++) {
        uint32_t off = (uint32_t)rd32(buf + tbl + 4 * c);
        if (off + 6 > sz)
            goto fail;
        total_parts += buf[off + 5];
    }
    m->cells = calloc((size_t)m->ncells, sizeof(MapCell));
    m->part_pool = calloc(total_parts ? total_parts : 1, sizeof(MapPart));
    int gw = 2 * m->w - 1, gh = 2 * m->h - 1;
    m->grid = calloc((size_t)gw * gh, sizeof(MapCell *));
    if (!m->cells || !m->part_pool || !m->grid)
        goto fail;

    m->min_x = m->min_y = 1 << 30;
    m->max_x = m->max_y = -(1 << 30);
    MapPart *pp = m->part_pool;
    int c = 0;
    int smax = (gw - 1) + (gh - 1);
    for (int s = 0; s <= smax; s += 2) {
        int ilo = s - (gh - 1) > 0 ? s - (gh - 1) : 0;
        int ihi = s < gw - 1 ? s : gw - 1;
        for (int i = ilo; i <= ihi; i++) {
            int j = s - i;
            if (c >= m->ncells)
                goto fail;
            uint32_t off = (uint32_t)rd32(buf + tbl + 4 * c);
            const uint8_t *r = buf + off;
            MapCell *cell = &m->cells[c];
            cell->height = (int16_t)rd16(r);
            cell->attr0 = r[2];
            cell->attr1 = r[3];
            cell->terrain = r[4];
            cell->nparts = r[5];
            cell->i = (int16_t)i;
            cell->j = (int16_t)j;
            if (off + 6 + 14u * cell->nparts > sz)
                goto fail;
            cell->parts = pp;
            int ax, ay;
            map_anchor(i, j, &ax, &ay);
            for (int p = 0; p < cell->nparts; p++) {
                const uint8_t *q = r + 6 + 14 * p;
                MapPart *pt = pp++;
                pt->sheet = q[0];
                pt->flag = q[1];
                pt->x0 = rd16(q + 2);
                pt->y0 = rd16(q + 4);
                pt->x1 = rd16(q + 6);
                pt->y1 = rd16(q + 8);
                pt->ox = (int16_t)rd16(q + 10);
                pt->oy = (int16_t)rd16(q + 12);
                int x0 = ax + pt->ox, y0 = ay + pt->oy;
                int x1 = x0 + (pt->x1 - pt->x0), y1 = y0 + (pt->y1 - pt->y0);
                if (x0 < m->min_x) m->min_x = x0;
                if (y0 < m->min_y) m->min_y = y0;
                if (x1 > m->max_x) m->max_x = x1;
                if (y1 > m->max_y) m->max_y = y1;
            }
            m->grid[j * gw + i] = cell;
            c++;
        }
    }
    if (c != m->ncells)
        goto fail;

    /* tile sheets */
    for (int k = 0; k < m->nsheets; k++) {
        char name[17];
        memcpy(name, buf + 0x40 + 16 * k, 16);
        name[16] = '\0';
        size_t n = strlen(name);
        while (n > 0 && name[n - 1] == '.')
            name[--n] = '\0';
        char bpath[64];
        snprintf(bpath, sizeof(bpath), "MAP/%s", name);
        SDL_Surface *raw = video_load_bmp(bpath);
        if (!raw) {
            fprintf(stderr, "map: missing sheet %s\n", bpath);
            continue;
        }
        int key = raw->format->BitsPerPixel == 8 ? guess_sheet_key(m, k, raw) : -1;
        m->sheets[k] = video_to_argb(raw, key);
        SDL_FreeSurface(raw);
    }
    free(buf);
    return m;

fail:
    fprintf(stderr, "map: bad or missing %s\n", path);
    free(buf);
    map_free(m);
    return NULL;
}

void map_free(Map *m)
{
    if (!m)
        return;
    for (int k = 0; k < MAP_MAX_SHEETS; k++)
        SDL_FreeSurface(m->sheets[k]);
    free(m->cells);
    free(m->part_pool);
    free(m->grid);
    free(m);
}

MapCell *map_cell(const Map *m, int i, int j)
{
    int gw = 2 * m->w - 1, gh = 2 * m->h - 1;
    if (i < 0 || j < 0 || i >= gw || j >= gh)
        return NULL;
    return m->grid[j * gw + i];
}

void map_draw_cell(const Map *m, const MapCell *c, SDL_Surface *dst, int camx, int camy)
{
    int ax, ay;
    map_anchor(c->i, c->j, &ax, &ay);
    for (int p = 0; p < c->nparts; p++) {
        const MapPart *pt = &c->parts[p];
        if (pt->sheet >= m->nsheets || !m->sheets[pt->sheet])
            continue;
        SDL_Rect src = {pt->x0, pt->y0, pt->x1 - pt->x0, pt->y1 - pt->y0};
        SDL_Rect d = {ax + pt->ox - camx, ay + pt->oy - camy, 0, 0};
        if (d.x >= dst->w || d.y >= dst->h || d.x + src.w <= 0 || d.y + src.h <= 0)
            continue;
        SDL_BlitSurface(m->sheets[pt->sheet], &src, dst, &d);
    }
}

void map_draw(const Map *m, SDL_Surface *dst, int camx, int camy)
{
    for (int c = 0; c < m->ncells; c++)
        map_draw_cell(m, &m->cells[c], dst, camx, camy);
}
