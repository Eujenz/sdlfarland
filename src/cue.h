/* CUE sheet reader for the CD-DA music image (shared by audio.c and config.c). */
#ifndef FARLAND_CUE_H
#define FARLAND_CUE_H

#include <stdio.h>

#define CUE_MAX_TRACKS 99
#define CUE_MAX_FILES  CUE_MAX_TRACKS
#define CUE_SECTOR     2352

typedef struct {
    int ntracks;                          /* highest TRACK number seen */
    int nfiles;
    int file[CUE_MAX_TRACKS + 2];         /* track -> index into path[], -1 = no INDEX 01 */
    int lba[CUE_MAX_TRACKS + 2];          /* track -> INDEX 01 in sectors, relative to its own file */
    long long sectors[CUE_MAX_FILES];     /* size of each data file in sectors */
    char path[CUE_MAX_FILES][1024];       /* resolved data file paths */
} CueSheet;

/* Reads `cue_path` and resolves every FILE next to the CUE.  Accepts a UTF-8 BOM, quoted or unquoted FILE names, CRLF or LF,
 * one image file or one file per track, a FILE given with a folder (its base name is tried next to the CUE), a different case of
 * the name, and, when the named file is missing, `<cue name>.bin` or the only .bin next to the CUE (a renamed image).
 * Returns 0 when at least one track has a readable data file; otherwise -1 and a reason in `why` (may be NULL). */
int cue_parse(const char *cue_path, CueSheet *cs, char *why, size_t why_n);

/* fopen that takes a UTF-8 path on Windows (falls back to the ANSI code page), plain fopen elsewhere. */
FILE *cue_fopen(const char *path, const char *mode);

#endif
