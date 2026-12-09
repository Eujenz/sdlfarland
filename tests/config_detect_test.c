/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Game folder / CUE auto-detection (config_resolve). Builds temp trees with dummy FS.EXE / FS2.EXE and
 * checks which folder, game and CUE are picked. Writes only below out/detect_test/.
 * Build: ninja -C build config_detect_test (sources: CMakeLists.txt). Run: timeout 60 build/config_detect_test.exe */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <windows.h>
#define getcwd _getcwd
#define MKDIR(p) _mkdir(p)
#define CHDIR(p) _chdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0777)
#define CHDIR(p) chdir(p)
#endif

#include "config.h"
#include "cue.h"
#include "u8file.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static char root[1024];

static void put(const char *rel, const char *text)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "wb");
    if (!f) {
        puts(p);
        return;
    }
    fputs(text, f);
    fclose(f);
}

/* A data file of `sectors` 2352-byte sectors. */
static void put_bin(const char *rel, int sectors)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "wb");
    if (!f) {
        puts(p);
        return;
    }
    static char z[2352];
    for (int i = 0; i < sectors; i++)
        fwrite(z, 1, sizeof z, f);
    fclose(f);
}

/* A usable one-track CUE and its 2-sector image (the CUE names the image by its base name). */
static void put_cue(const char *cue_rel, const char *bin_rel)
{
    const char *b = strrchr(bin_rel, '/');
    char text[600];
    snprintf(text, sizeof text, "FILE \"%s\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n", b ? b + 1 : bin_rel);
    put(cue_rel, text);
    put_bin(bin_rel, 2);
}

static void touch(const char *rel)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    FILE *f = fopen(p, "wb");
    if (!f)
        puts(p);
    if (f)
        fclose(f);
}

static void mkd(const char *rel)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    MKDIR(p);
}

/* <base>/FS (FS.EXE + DATA) and/or <base>/FS2 (FS2.EXE + DATA) */
static void make_game(const char *base, int g1, int g2)
{
    char p[512];
    mkd(base);
    if (g1) {
        snprintf(p, sizeof p, "%s/FS", base); mkd(p);
        snprintf(p, sizeof p, "%s/FS/DATA", base); mkd(p);
        snprintf(p, sizeof p, "%s/FS/FS.EXE", base); touch(p);
        snprintf(p, sizeof p, "%s/FS/MIDI", base); mkd(p);
    }
    if (g2) {
        snprintf(p, sizeof p, "%s/FS2", base); mkd(p);
        snprintf(p, sizeof p, "%s/FS2/DATA", base); mkd(p);
        snprintf(p, sizeof p, "%s/FS2/FS2.EXE", base); touch(p);
        snprintf(p, sizeof p, "%s/FS2/MIDI", base); mkd(p);
    }
}

/* run in <root>/<where> as cwd and exe folder */
static void enter(const char *where)
{
    static char b[1100];
    snprintf(b, sizeof b, "%s/%s", root, where);
    if (CHDIR(b) != 0)
        puts("chdir failed");
    strcat(b, "/");
    config_set_base_override(b);
}

static int ends(const char *s, const char *tail)
{
    size_t a = strlen(s), b = strlen(tail);
    return a >= b && strcmp(s + a - b, tail) == 0;
}

static void show(const char *tag, const Config *c)
{
    printf("%-34s game=%d dir=%s cd=%s\n", tag, c->game, c->game_dir, c->cd_image[0] ? c->cd_image : "-");
}

int main(void)
{
    snprintf(root, sizeof root, "out/detect_test");
    MKDIR("out");
    MKDIR(root);
    /* make root absolute so chdir does not break relative paths */
    {
        char tmp[900];
        if (!getcwd(tmp, sizeof tmp))
            return 2;
        snprintf(root, sizeof root, "%s/out/detect_test", tmp);
    }
    {   /* start from an empty tree: leftovers must not hide a bug */
        char cmd[2200];
#ifdef _WIN32
        snprintf(cmd, sizeof cmd, "rmdir /s /q \"%s\" >nul 2>&1", root);
#else
        snprintf(cmd, sizeof cmd, "rm -rf \"%s\"", root);
#endif
        (void)system(cmd);
        MKDIR(root);
    }
    Config c;

    /* A: FS and FS2 side by side, no CUE */
    make_game("A", 1, 1);
    enter("A");
    config_defaults(&c);
    config_resolve(&c, 0, NULL, NULL);
    show("A default", &c);
    CHECK(c.game == 1 && ends(c.game_dir, "FS") && !ends(c.game_dir, "FS2"));
    CHECK(c.cd_image[0] == 0 && c.music == MUSIC_MIDI);

    config_defaults(&c);
    config_resolve(&c, 2, NULL, NULL);
    show("A --fs2", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    config_defaults(&c);
    c.game = 2; /* cfg game=2 */
    config_resolve(&c, 0, NULL, NULL);
    show("A cfg game=2", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    config_defaults(&c);
    config_resolve(&c, 0, "FS2", NULL);
    show("A explicit FS2 dir", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    config_defaults(&c);
    config_resolve(&c, 0, "FS", NULL);
    show("A explicit FS dir", &c);
    CHECK(c.game == 1 && ends(c.game_dir, "FS"));

    config_defaults(&c);
    config_resolve(&c, 2, "FS", NULL); /* the folder wins over --fs2 */
    show("A --fs2 + explicit FS dir", &c);
    CHECK(c.game == 1 && ends(c.game_dir, "FS"));

    /* stale cfg: game_dir=FS game=1 then --fs2 */
    config_defaults(&c);
    snprintf(c.game_dir, sizeof c.game_dir, "FS");
    config_resolve(&c, 2, NULL, NULL);
    show("A stale cfg FS + --fs2", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    config_defaults(&c);
    snprintf(c.game_dir, sizeof c.game_dir, "FS2");
    c.game = 2;
    config_resolve(&c, 0, NULL, NULL);
    show("A cfg FS2 kept", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    config_defaults(&c);
    snprintf(c.game_dir, sizeof c.game_dir, "FS2");
    c.game = 1; /* saved folder is FS2 but game says 1: the folder decides */
    config_resolve(&c, 0, NULL, NULL);
    show("A cfg FS2 but game=1", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    /* B: only FS present, --fs2 cannot be honoured */
    make_game("B", 1, 0);
    enter("B");
    config_defaults(&c);
    config_resolve(&c, 2, NULL, NULL);
    show("B only FS, --fs2", &c);
    CHECK(c.game == 1 && ends(c.game_dir, "FS"));

    /* C: shared ISO folder with both CUEs next to FS and FS2 */
    make_game("C", 1, 1);
    mkd("C/ISO");
    put_cue("C/ISO/FS2_Music.CUE", "C/ISO/FS2_Music.BIN");
    put_cue("C/ISO/FS_Music.CUE", "C/ISO/FS_Music.BIN");
    enter("C");
    config_defaults(&c);
    config_resolve(&c, 0, NULL, NULL);
    show("C ISO game 1", &c);
    CHECK(c.game == 1 && strstr(c.cd_image, "FS_Music") && !strstr(c.cd_image, "FS2_") && c.music == MUSIC_CD);
    config_defaults(&c);
    config_resolve(&c, 2, NULL, NULL);
    show("C ISO game 2", &c);
    CHECK(c.game == 2 && strstr(c.cd_image, "FS2_Music"));

    /* stale cd_image from the other game */
    config_defaults(&c);
    snprintf(c.game_dir, sizeof c.game_dir, "FS");
    snprintf(c.cd_image, sizeof c.cd_image, "ISO/FS_Music.CUE");
    config_resolve(&c, 2, NULL, NULL);
    show("C stale cd + --fs2", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2") && strstr(c.cd_image, "FS2_Music"));
    config_defaults(&c);
    snprintf(c.cd_image, sizeof c.cd_image, "ISO/FS_Music.CUE");
    config_resolve(&c, 2, NULL, "ISO/FS_Music.CUE"); /* explicit --cd is kept as given */
    show("C explicit --cd kept", &c);
    CHECK(c.game == 2 && strstr(c.cd_image, "FS_Music") && !strstr(c.cd_image, "FS2_"));

    /* D: a wrong-game CUE in the game folder must not beat the right one in ISO */
    make_game("D", 1, 1);
    mkd("D/ISO");
    touch("D/FS/FS2_Other.cue");
    touch("D/ISO/FS_Music.cue");
    enter("D");
    config_defaults(&c);
    config_resolve(&c, 0, NULL, NULL);
    show("D wrong cue in folder", &c);
    CHECK(c.game == 1 && strstr(c.cd_image, "ISO/FS_Music"));

    /* E: a CUE inside each game folder */
    make_game("E", 1, 1);
    touch("E/FS/Disc.cue");
    touch("E/FS2/Disc2.cue");
    enter("E");
    config_defaults(&c);
    config_resolve(&c, 0, NULL, NULL);
    show("E cue in FS", &c);
    CHECK(c.game == 1 && strstr(c.cd_image, "/FS/Disc.cue"));
    config_defaults(&c);
    config_resolve(&c, 2, NULL, NULL);
    show("E cue in FS2", &c);
    CHECK(c.game == 2 && strstr(c.cd_image, "/FS2/Disc2.cue"));

    /* F: the real FS2 install keeps its exe name FS.EXE; the folder name FS2 decides */
    mkd("F");
    mkd("F/FS2");
    mkd("F/FS2/DATA");
    touch("F/FS2/FS.EXE");
    enter("F");
    config_defaults(&c);
    config_resolve(&c, 0, "FS2", NULL);
    show("F FS2 folder holding FS.EXE", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    /* G: an FS2 install in a folder with any name, exe named FS.EXE: the FS2-only data file decides */
    mkd("G");
    mkd("G/Farland2");
    mkd("G/Farland2/DATA");
    touch("G/Farland2/FS.EXE");
    touch("G/Farland2/DATA/STAFF.LST");
    mkd("G/Farland1");
    mkd("G/Farland1/DATA");
    touch("G/Farland1/FS.EXE");
    touch("G/Farland1/DATA/ENDING.TXT");
    enter("G");
    config_defaults(&c);
    config_resolve(&c, 0, "Farland2", NULL);
    show("G FS2 data in a folder named Farland2", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "Farland2"));
    config_defaults(&c);
    config_resolve(&c, 0, "Farland1", NULL);
    show("G FS1 data in a folder named Farland1", &c);
    CHECK(c.game == 1 && ends(c.game_dir, "Farland1"));

    /* music_explicit keeps the user's choice */
    config_defaults(&c);
    c.music_explicit = 1;
    c.music = MUSIC_OFF;
    config_resolve(&c, 0, NULL, NULL);
    CHECK(c.music == MUSIC_OFF);

    /* I: farland.exe copied into the FS2 folder, FS1 right next to it (../FS), cfg from an FS1 install */
    make_game("I", 1, 1);
    enter("I/FS2");
    config_defaults(&c);
    c.game = 1;
    snprintf(c.game_dir, sizeof c.game_dir, ".");
    config_resolve(&c, 0, NULL, NULL);
    show("I exe in FS2, cfg game=1 dir=.", &c);
    CHECK(c.game == 2 && strcmp(c.game_dir, ".") == 0);
    config_defaults(&c);
    c.game = 1;
    config_resolve(&c, 0, NULL, NULL);
    show("I exe in FS2, cfg game=1 no dir", &c);
    CHECK(c.game == 2 && strcmp(c.game_dir, ".") == 0);
    enter("I/FS");
    config_defaults(&c);
    config_resolve(&c, 2, NULL, NULL);
    show("I exe in FS, --fs2", &c);
    CHECK(c.game == 2 && ends(c.game_dir, "FS2"));

    /* H: a source is kept only when its files were found (FS.EXE greys out what it cannot use) */
    mkd("H");
    mkd("H/FS");
    mkd("H/FS/DATA");
    touch("H/FS/FS.EXE");
    enter("H");
    config_defaults(&c);
    c.music_explicit = 1;
    c.music = MUSIC_MIDI;
    config_resolve(&c, 0, NULL, NULL);
    show("H no MIDI, no CUE", &c);
    CHECK(c.music == MUSIC_OFF && !config_music_ok(&c, MUSIC_MIDI) && !config_music_ok(&c, MUSIC_CD));
    mkd("H/FS/ISO");
    touch("H/FS/ISO/FS_Music.CUE"); /* empty CUE: not usable, CD stays greyed */
    config_defaults(&c);
    c.music_explicit = 1;
    c.music = MUSIC_MIDI;
    config_resolve(&c, 0, NULL, NULL);
    show("H empty CUE", &c);
    CHECK(c.music == MUSIC_OFF && !config_music_ok(&c, MUSIC_CD));
    put("H/FS/ISO/FS_Music.CUE", "FILE \"FS_Music.BIN\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n"
                                 "  TRACK 02 AUDIO\r\n    INDEX 01 00:00:10\r\n");
    put_bin("H/FS/ISO/FS_Music.BIN", 20);
    config_defaults(&c);
    c.music_explicit = 1;
    c.music = MUSIC_MIDI;
    config_resolve(&c, 0, NULL, NULL);
    show("H CUE only, cfg midi", &c);
    CHECK(c.music == MUSIC_CD && config_music_ok(&c, MUSIC_CD) && !config_music_ok(&c, MUSIC_MIDI));
    mkd("H/FS/midi");
    config_defaults(&c);
    c.music_explicit = 1;
    c.music = MUSIC_MIDI;
    config_resolve(&c, 0, NULL, NULL);
    show("H both, cfg midi kept", &c);
    CHECK(c.music == MUSIC_MIDI && config_music_ok(&c, MUSIC_CD));

    /* J: CUE sheets as players have them (cue_parse): BOM, unquoted name, folder in FILE, renamed image, no FILE */
    {
        static const struct { const char *name, *cue; int ok, tracks; } J[] = {
            {"BOM", "\xEF\xBB\xBF" "FILE \"a.bin\" BINARY\r\n  TRACK 01 AUDIO\r\n    INDEX 01 00:00:00\r\n", 1, 1},
            {"unquoted", "FILE a.bin BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n", 1, 1},
            {"folder in FILE", "FILE \"D:\\rips\\A.BIN\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n", 1, 1},
            {"renamed image", "FILE \"gone.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n", 1, 1},
            {"no FILE", "  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n", 0, 0},
        };
        mkd("J");
        put_bin("J/a.bin", 4);
        for (size_t i = 0; i < sizeof J / sizeof J[0]; i++) {
            put("J/t.cue", J[i].cue);
            CueSheet cs;
            char why[256], p[1200];
            snprintf(p, sizeof p, "%s/J/t.cue", root);
            int r = cue_parse(p, &cs, why, sizeof why);
            printf("J %-34s r=%d tracks=%d files=%d %s\n", J[i].name, r, cs.ntracks, cs.nfiles, why);
            CHECK((r == 0) == J[i].ok && (!J[i].ok || (cs.ntracks == J[i].tracks && cs.file[1] == 0 && cs.sectors[0] == 4)));
        }
        /* K: one data file per track (INDEX 01 relative to its own file) */
        mkd("K");
        put_bin("K/t1.bin", 3);
        put_bin("K/t2.bin", 5);
        put("K/t.cue", "FILE \"t1.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"
                       "FILE \"t2.bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:00:02\n");
        CueSheet cs;
        char p[1200];
        snprintf(p, sizeof p, "%s/K/t.cue", root);
        int r = cue_parse(p, &cs, NULL, 0);
        printf("K one file per track               r=%d tracks=%d files=%d lba2=%d\n", r, cs.ntracks, cs.nfiles, cs.lba[2]);
        CHECK(r == 0 && cs.ntracks == 2 && cs.nfiles == 2 && cs.file[2] == 1 && cs.lba[2] == 2 && cs.sectors[1] == 5);
    }

    /* L: a non-ASCII folder given as UTF-8 (SDL_GetBasePath, farland.cfg). A plain fopen() takes the ANSI code page on
     * Windows and fails here; every open must go through u8_fopen() (src/u8file.h). */
    {
        char d[1200], cue[1300], bin[1300];
        snprintf(d, sizeof d, "%s/L_\xE9\x9F\xB3\xE6\xA8\x82", root); /* "L_音樂" */
#ifdef _WIN32
        wchar_t wd[1200];
        MultiByteToWideChar(CP_UTF8, 0, d, -1, wd, 1200);
        _wmkdir(wd);
#else
        MKDIR(d);
#endif
        snprintf(cue, sizeof cue, "%s/t.cue", d);
        snprintf(bin, sizeof bin, "%s/t.bin", d);
        FILE *f = u8_fopen(bin, "wb");
        static char z[2352];
        for (int i = 0; f && i < 3; i++)
            fwrite(z, 1, sizeof z, f);
        if (f)
            fclose(f);
        f = u8_fopen(cue, "wb");
        if (f) {
            fputs("FILE \"t.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n", f);
            fclose(f);
        }
        CueSheet cs;
        int r = cue_parse(cue, &cs, NULL, 0);
        printf("L non-ASCII (UTF-8) folder          r=%d tracks=%d sectors=%d\n", r, cs.ntracks, r ? 0 : cs.sectors[0]);
        CHECK(r == 0 && cs.ntracks == 1 && cs.sectors[0] == 3);
        Config c;
        config_defaults(&c);
        snprintf(c.cd_image, sizeof c.cd_image, "%s", cue);
        CHECK(config_music_ok(&c, MUSIC_CD));
    }

    printf(fails ? "config_detect_test: %d FAILED\n" : "config_detect_test: ALL PASS\n", fails);
    return fails ? 1 : 0;
}
