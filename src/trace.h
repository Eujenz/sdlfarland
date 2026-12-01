/* State trace for original-vs-port comparison (docs/state-trace.md). */
#ifndef FARLAND_TRACE_H
#define FARLAND_TRACE_H

#include <stdarg.h>

#include <SDL.h>

struct Game;

extern int g_trace_step;
int trace_open(const char *path);
void trace_close(void);
int trace_on(void);
/* call once per main-loop iteration after game_update(); emits a line when the state changed (>= 33 ms apart) */
void trace_frame(struct Game *g, Uint32 now);

#endif
