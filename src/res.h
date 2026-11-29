/* Resource access: locates files inside the user-supplied game directory.
 * Original files may be SZDD-compressed (MS COMPRESS / LZ32); they are
 * transparently decompressed on load, so users can copy the install as-is. */
#ifndef FARLAND_RES_H
#define FARLAND_RES_H

#include <stddef.h>
#include <stdint.h>

/* Set the game data root, e.g. ".../TGL/FS". Returns 0 on success. */
int res_init(const char *game_dir);

/* Load "<root>/<relpath>" fully into memory (decompressing SZDD).
 * relpath uses '/' separators; lookup is case-insensitive.
 * Returns malloc'd buffer (caller frees) or NULL. */
uint8_t *res_load(const char *relpath, size_t *out_size);

/* Decompress an SZDD buffer. Returns malloc'd buffer or NULL. */
uint8_t *res_szdd_decompress(const uint8_t *in, size_t in_size, size_t *out_size);

#endif
