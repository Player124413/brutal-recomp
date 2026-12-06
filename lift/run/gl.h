/* What SDL needs from the graphics layer: the dummy (imports_gl.c) or the real
   one on EGL (gl/real.c). */
#ifndef GL_LAYER_H
#define GL_LAYER_H
#include "runtime.h"
extern unsigned draw_calls;
u32 gl_create_context(void);
int gl_make_current(u32 context); /* 0 releases */
/* wall time (ns) spent inside the GL wrappers and in the buffer swap, for the STATS report */
extern unsigned long long gl_spent, swap_spent;
extern int gl_timing; /* GLTIME=1: measure the time of every GL call */
unsigned long long time_ns(void);
void gl_profile_report(unsigned frames); /* STATS: the slowest GL functions */
void frame_stats(void);           /* count a presented frame, STATS=1 reports */
void gl_swap(void);               /* before a frame is presented */
/* contexts made elsewhere (a window): resolve functions through address */
void gl_use_host(void *(*address)(const char *name));
#endif
