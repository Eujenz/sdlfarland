#include "script.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"
#include "fs2.h"

/* Argument grammar for FS1 (from FS.EXE, tools/re/evdis.py): I int, S string,
 * L string only if first int != 0. Index = opcode. */
static const char *const G1[0x40] = {
    [0x01] = "I", [0x02] = "I", [0x03] = "I", [0x04] = "IL", [0x05] = "IL", [0x06] = "S", [0x07] = "IS",
    [0x08] = "ISI", [0x09] = "", [0x0A] = "I", [0x0B] = "I", [0x0C] = "II", [0x0D] = "I", [0x0E] = "I",
    [0x0F] = "II", [0x10] = "S", [0x11] = "I", [0x12] = "IIIII", [0x13] = "SIII", [0x14] = "III",
    [0x15] = "I", [0x16] = "II", [0x17] = "II", [0x18] = "I", [0x19] = "ISS", [0x1A] = "I", [0x1B] = "",
    [0x1C] = "III", [0x1D] = "", [0x1E] = "", [0x1F] = "II", [0x20] = "S", [0x21] = "I", [0x22] = "",
    [0x23] = "", [0x24] = "", [0x25] = "II", [0x26] = "III", [0x27] = "IS", [0x28] = "IS", [0x29] = "V",
    [0x2A] = "V", [0x2B] = "V", [0x2C] = "V", [0x2D] = "", [0x2E] = "S", [0x2F] = "", [0x30] = "",
    [0x31] = "*", [0x32] = "SI", [0x33] = "", [0x34] = "I", [0x35] = "", [0x36] = "",
    /* FS2 additions */
    [0x37] = "II", [0x3A] = "II", [0x3B] = "SI", [0x3C] = "IS", [0x3D] = "S", [0x3E] = "S", [0x3F] = "I",
};

/* FS1 SYS sub-command argument shapes (FS.EXE 0x40fb30). */
static const char *const SUB1[56] = {
    [1] = "", [2] = "I", [3] = "II", [4] = "", [5] = "II", [6] = "", [7] = "", [8] = "", [9] = "I", [10] = "",
    [11] = "", [12] = "", [13] = "I", [14] = "", [15] = "I", [16] = "I", [17] = "I", [18] = "I", [19] = "I",
    [20] = "", [21] = "", [22] = "", [23] = "", [24] = "I", [25] = "", [26] = "II", [27] = "", [28] = "I",
    [29] = "", [30] = "", [31] = "I", [32] = "I", [33] = "I", [34] = "I", [35] = "", [36] = "", [37] = "",
    [38] = "", [39] = "I", [40] = "I", [41] = "I", [42] = "I", [43] = "", [44] = "", [45] = "I", [46] = "I",
    [47] = "", [48] = "I", [49] = "I", [50] = "", [51] = "S", [52] = "I", [53] = "", [54] = "I", [55] = "",
};

static int valid_op(int op)
{
    return op == 0xFF || op == 0 || (op < 0x40 && G1[op] != NULL);
}

typedef struct {
    const uint8_t *d;
    size_t n, p;
    int err;
} Rd;

static int32_t rnum(Rd *r)
{
    if (r->p >= r->n) {
        r->err = 1;
        return 0;
    }
    uint8_t b = r->d[r->p];
    if (b == 0x80) {
        if (r->p + 5 > r->n) {
            r->err = 1;
            return 0;
        }
        const uint8_t *q = r->d + r->p + 1;
        r->p += 5;
        return (int32_t)((uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16) | ((uint32_t)q[3] << 24));
    }
    r->p++;
    return (int8_t)b;
}

static const char *rstr(Rd *r)
{
    size_t q = r->p;
    while (q < r->n && r->d[q] != 0)
        q++;
    if (q >= r->n) {
        r->err = 1;
        return "";
    }
    const char *s = (const char *)r->d + r->p;
    r->p = q + 1;
    return s;
}

/* Start of the next command after position q (for variable-length args),
 * same heuristic as tools/parse_event.py Reader.boundary. */
static size_t boundary(const Rd *r, size_t q)
{
    const uint8_t *d = r->d;
    size_t n = r->n;
    while (q < n) {
        if (d[q] == 0xFF) {
            if (q + 1 >= n)
                return q;
            uint8_t nx = d[q + 1];
            if (nx != 0xFF) {
                if (valid_op(nx))
                    return q;
            } else {
                if (q + 2 < n && d[q + 2] != 0xFF && valid_op(d[q + 2])) {
                    q++;
                    continue;
                }
                if (q + 3 < n && d[q + 2] == 0xFF && valid_op(d[q + 3]))
                    return q;
                if (q + 2 >= n || (d[q + 2] == 0xFF && q + 3 >= n))
                    return q;
            }
        }
        q++;
    }
    return n;
}

static void push_int(Inst *in, int32_t v)
{
    if (in->nargs < SCRIPT_MAX_ARGS)
        in->args[in->nargs++] = v;
}

static void push_str(Inst *in, const char *s)
{
    if (in->nstrs < 2)
        in->strs[in->nstrs++] = s;
}

static int decode_one(Rd *r, Inst *in, int game)
{
    memset(in, 0, sizeof(*in));
    in->offset = (uint32_t)r->p;
    if (r->d[r->p] != 0xFF) {
        /* data defect: resync on the next 'ff <valid op>' */
        size_t q = r->p;
        while (q + 1 < r->n && !(r->d[q] == 0xFF && valid_op(r->d[q + 1])))
            q++;
        r->p = q + 1 < r->n ? q : r->n;
        in->op = OP_GARBAGE;
        return 0;
    }
    int op = r->d[r->p + 1];
    r->p += 2;
    in->op = (uint16_t)op;
    if (op == 0xFF)
        return 0;
    if (op == OP_SYS) {
        in->sub = (int16_t)rnum(r);
        const char *shape = game == 1 ? (in->sub >= 1 && in->sub < 56 ? SUB1[in->sub] : NULL)
                                      : fs2_sys_shape(in->sub);
        if (shape) {
            for (const char *k = shape; *k; k++)
                if (*k == 'I' || *k == 'U')
                    push_int(in, rnum(r));
                else
                    push_str(in, rstr(r));
        } else {
            /* FS2 (different table): string subs 8, 0x33, 0x1A(N S); else ints to boundary */
            size_t q = boundary(r, r->p);
            if (in->sub == 0x1A && r->p < q)
                push_int(in, rnum(r));
            if ((in->sub == 0x08 || in->sub == 0x33 || in->sub == 0x1A) && r->p < q)
                push_str(in, rstr(r));
            while (r->p < q && !r->err)
                push_int(in, rnum(r));
            if (r->p > q)
                r->p = q;
        }
        return r->err ? -1 : 0;
    }
    if (op >= 0x40 || !G1[op])
        return -1;
    const char *g = G1[op];
    if (*g == '*') {
        size_t q = boundary(r, r->p);
        while (r->p < q && !r->err)
            push_int(in, rnum(r));
        return r->err ? -1 : 0;
    }
    if (*g == 'V') {
        /* var op: either 'x' NUL N, or N N */
        if (r->p + 1 < r->n && r->d[r->p] >= 0x41 && r->d[r->p] < 0x7F && r->d[r->p + 1] == 0) {
            push_int(in, r->d[r->p]); /* letter as its ASCII code */
            r->p += 2;
            push_int(in, rnum(r));
        } else {
            push_int(in, rnum(r));
            push_int(in, rnum(r));
        }
        return r->err ? -1 : 0;
    }
    for (const char *k = g; *k; k++) {
        if (*k == 'I')
            push_int(in, rnum(r));
        else if (*k == 'S')
            push_str(in, rstr(r));
        else if (*k == 'L') {
            if (in->nargs > 0 && in->args[0] != 0)
                push_str(in, rstr(r));
        }
    }
    return r->err ? -1 : 0;
}

Script *script_load(int no, int game)
{
    char path[64];
    if (game == 2)
        snprintf(path, sizeof(path), "DATA/event%02d.dat", no);
    else
        snprintf(path, sizeof(path), "DATA/EVENT%02d.DAT", no);
    size_t sz = 0;
    uint8_t *buf = res_load(path, &sz);
    if (!buf)
        return NULL;
    Script *s = calloc(1, sizeof(*s));
    s->buf = buf;
    s->size = sz;
    s->game = game;

    /* header: label NUL u32, until 0xFF */
    size_t p = 0;
    int cap_l = 16;
    s->labels = malloc(sizeof(Label) * (size_t)cap_l);
    uint32_t *loffs = malloc(sizeof(uint32_t) * (size_t)cap_l);
    while (p < sz && buf[p] != 0xFF) {
        size_t q = p;
        while (q < sz && buf[q])
            q++;
        if (q + 5 > sz)
            break;
        if (s->nlabels == cap_l) {
            cap_l *= 2;
            s->labels = realloc(s->labels, sizeof(Label) * (size_t)cap_l);
            loffs = realloc(loffs, sizeof(uint32_t) * (size_t)cap_l);
        }
        Label *L = &s->labels[s->nlabels];
        snprintf(L->name, sizeof(L->name), "%.*s", (int)(q - p), (const char *)buf + p);
        loffs[s->nlabels] = (uint32_t)buf[q + 1] | ((uint32_t)buf[q + 2] << 8) | ((uint32_t)buf[q + 3] << 16) |
                            ((uint32_t)buf[q + 4] << 24);
        s->nlabels++;
        p = q + 5;
    }

    int cap_i = 256;
    s->insts = malloc(sizeof(Inst) * (size_t)cap_i);
    Rd r = {buf, sz, p, 0};
    while (r.p < r.n) {
        if (s->ninsts == cap_i) {
            cap_i *= 2;
            s->insts = realloc(s->insts, sizeof(Inst) * (size_t)cap_i);
        }
        size_t before = r.p;
        if (decode_one(&r, &s->insts[s->ninsts], game) != 0) {
            fprintf(stderr, "script %s: decode error at 0x%zx (op %02x)\n", path, before,
                    before + 1 < sz ? buf[before + 1] : 0);
            break;
        }
        s->ninsts++;
        if (r.p <= before)
            break;
    }
    /* labels -> first instruction at or after the label offset */
    for (int k = 0; k < s->nlabels; k++) {
        int idx = s->ninsts;
        for (int i = 0; i < s->ninsts; i++)
            if (s->insts[i].offset >= loffs[k]) {
                idx = i;
                break;
            }
        s->labels[k].inst = idx;
    }
    free(loffs);
    return s;
}

void script_free(Script *s)
{
    if (!s)
        return;
    free(s->buf);
    free(s->insts);
    free(s->labels);
    free(s);
}

int script_find_label(const Script *s, const char *name)
{
    for (int k = 0; k < s->nlabels; k++)
        if (SDL_strcasecmp(s->labels[k].name, name) == 0)
            return s->labels[k].inst;
    return -1;
}

const char *script_op_name(int op)
{
    switch (op) {
    case OP_SYS: return "SYS";
    case OP_WAIT: return "WAIT";
    case OP_FADE_IN: return "FADE_IN";
    case OP_FADE_OUT: return "FADE_OUT";
    case OP_FACE_TOP: return "FACE_TOP";
    case OP_FACE_BOTTOM: return "FACE_BOTTOM";
    case OP_SAY: return "SAY";
    case OP_ANIM: return "ANIM";
    case OP_WAIT_FX: return "WAIT_FX";
    case OP_LOAD_MAP: return "LOAD_MAP";
    case OP_LOAD_UNITS: return "LOAD_UNITS";
    case OP_PATH: return "PATH";
    case OP_HOURGLASS: return "HOURGLASS";
    case OP_END: return "END";
    default: return "?";
    }
}
