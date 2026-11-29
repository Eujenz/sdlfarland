/* Field: a loaded stage scene — map + units with sprites, camera, drawing.
 * Rules from docs/engine-exe.md "M1 answers" (FS.EXE 0x435ee0, 0x4366a8, 0x4357ef). */
#ifndef FARLAND_FIELD_H
#define FARLAND_FIELD_H

#include "map.h"
#include "stage.h"

typedef struct {
    Map *map;
    Stage stage;
    int scroll_x, scroll_y;
    Apd *system; /* SPRITE/SYSTEM.APD: shadows, status overlays, cursor */
} Field;

/* Load map `map_no` and units from STAGE`stage_no` (stage_no < 0: no units). */
int field_load(Field *f, int map_no, int stage_no);
void field_free(Field *f);

/* Centre the camera on tile (x,y). */
void field_center_on(Field *f, int x, int y);

void field_update(Field *f, Uint32 now);
void field_draw(Field *f, SDL_Surface *dst, Uint32 now);

#endif
