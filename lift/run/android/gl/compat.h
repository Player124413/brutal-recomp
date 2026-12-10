/* Desktop OpenGL on top of OpenGL ES 3.00, for Android.

   The game was written for desktop GL 2.x with a compatibility profile: GLSL 1.20
   shaders, ARB assembly programs (glProgramStringARB), glAlphaFunc, matrix stacks,
   S3TC textures, glMapBuffer/glGetBufferSubData, extensions that ES never had.
   The generated wrappers (gen_gl.py) call whatever gl_address() returns for a
   name, so this layer is installed in front of EGL's own lookup: everything a
   GLES driver can do goes to the driver unchanged, everything else is emulated
   here, and everything that cannot be emulated is counted and reported instead of
   failing silently.

   The one thing that must not be silent is a shader that does not translate: the
   game would draw nothing at all and the log would say nothing. Those are
   reported with the reason and the source. */
#ifndef GL_COMPAT_H
#define GL_COMPAT_H
#include <stdint.h>

/* Resolve a desktop GL name: the emulation first, then the driver. NULL if the
   name is neither. This is what gl_address() in gl/real.c asks first. */
void *gl_compat_address(const char *name);

/* A new context was made current: everything the emulation remembers about
   objects and state is for the old one (shaders and programs are per context). */
void gl_compat_new_context(void);

/* STATS: what could not be emulated, once every ten seconds. frame_stats() in
   imports_sdl.c calls this, next to gl_profile_report() and audio_report(). */
void gl_compat_report(unsigned frames);

#endif
