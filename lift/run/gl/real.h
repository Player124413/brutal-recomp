/* Shared by the handwritten and the generated parts of the real graphics layer. */
#ifndef GL_REAL_H
#define GL_REAL_H
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#include <EGL/egl.h>
#include "gl.h"

extern int gl_drawing; /* 0: draw calls are left out */
extern int gl_no_flush; /* NOFLUSH=1: glFlush does nothing (an experiment for the console) */
extern int gl_check;   /* GLERR=1: report the first error of every function */
void *gl_address(const char *name);
void gl_checked(const char *name);
/* Pointer arguments of GL are offsets into the bound buffer when there is one.
   No guest data lies below the image, so small values pass unchanged. */
static inline void *gl_pointer(u32 a) { return a < 0x08000000u ? (void *)(uintptr_t)a : GPTR(a); }
/* A pointer to the host function, resolved on first use. */
#define REAL(name) \
    static __typeof__(&name) fp; \
    if (!fp && !(fp = (__typeof__(&name))gl_address(#name))) return

/* Every wrapper counts its calls; GLTIME=1 also measures the time (two clock readings per call, which costs
   more than many of the calls themselves). */
typedef struct { unsigned long long ns, calls, skipped, run_ns; } GlProf;
typedef struct { GlProf *p; unsigned long long t0; } GlTimer;
static inline void gl_timer_end(GlTimer *t) {
    if (!t->t0) return;
    unsigned long long dt = time_ns() - t->t0;
    __atomic_add_fetch(&gl_spent, dt, __ATOMIC_RELAXED);
    __atomic_add_fetch(&t->p->ns, dt, __ATOMIC_RELAXED);
}
/* GLTIME=1 with the GL thread: the time of the call where it is run, not where it is queued */
static inline void gl_run_end(GlTimer *t) { if (t->t0) t->p->run_ns += time_ns() - t->t0; }
extern int gl_queue;
#define GL_RUN_TIMED(prof) GlTimer run_ __attribute__((cleanup(gl_run_end), unused)) = {prof, gl_timing && gl_queue ? time_ns() : 0}
extern int gl_who; /* GLWHO=1: report which threads make GL calls, switch contexts and present */
void gl_who_called(Cpu *c);
void gl_who_event(const char *what, u32 context);
#define GL_TIMED(prof) \
    GlProf *prof_ = (prof); \
    prof_->calls++; \
    if (gl_who) gl_who_called(c); \
    GlTimer timer_ __attribute__((cleanup(gl_timer_end), unused)) = {prof_, gl_timing ? time_ns() : 0}
GlProf *gl_prof_extra(const char *name); /* for the handwritten wrappers */
#define GL_COUNTED(name) static GlProf *extra_; if (!extra_) extra_ = gl_prof_extra(name); GL_TIMED(extra_)

/* thread.c: GLTHREAD=1 runs the render thread's GL calls on a thread of their own */
extern int gl_threading;
extern int gl_queue; /* the GL thread has the context and the game's threads queue their calls */
int gl_on_worker(void);
int gl_queued_here(void);
void gl_framebuffer_later(Cpu *c);
void gl_thread_start(void (*start)(void));
void gl_async(void (*fn)(Cpu *), Cpu *c, unsigned words);
void gl_async_copy(void (*fn)(Cpu *), Cpu *c, unsigned words, unsigned pointer, u32 count, u32 unit);
void gl_async_words(void (*fn)(Cpu *), const u32 *words, unsigned n, int pointer, const void *data, u32 bytes);
void gl_sync(void (*fn)(Cpu *), Cpu *c);
void gl_host(void (*fn)(void), int wait);
void gl_finish_queue(void);
void gl_thread_report(unsigned frames);
/* first thing in a handwritten wrapper: the game's thread has it run by the GL thread and waits */
#define GL_VIA_THREAD(name) if (gl_queued_here()) { gl_sync(imp_##name, c); return; }

/* cache.c: calls which change nothing are left out */
extern int gl_cache, gl_checking; /* GLCACHE=0 switches it off, GLCACHE=check compares with the driver */
void gl_buffers_changed(void);   /* real.c: buffers were changed in a way the copies of mapped buffers do not follow */
void gl_buffers_deleted(GLsizei n, const GLuint *ids);
void gl_map_report(unsigned frames);
void gl_cache_setup(void);
void gl_cache_reset(void);       /* something changed which the cache does not follow */
void gl_cache_new_context(void); /* this thread made a context current */
void gl_cache_uniforms(GLint location, GLsizei count); /* uniforms set by a function without a filter */
void gl_cache_report(void);
GLuint gl_cache_bound_buffer(GLenum target); /* ~0: not known */
int gl_skip_glActiveTexture(GLenum unit);
int gl_skip_glBindTexture(GLenum target, GLuint texture);
int gl_skip_glTexParameteri(GLenum target, GLenum name, GLint value);
int gl_skip_glUseProgram(GLuint program);
int gl_skip_glUniform1i(GLint location, GLint value);
int gl_skip_glUniform4fv(GLint location, GLsizei count, const GLfloat *value);
int gl_skip_glBindBuffer(GLenum target, GLuint buffer);
int gl_skip_glBindVertexArray(GLuint array);
int gl_skip_glEnableVertexAttribArray(GLuint index);
int gl_skip_glDisableVertexAttribArray(GLuint index);
int gl_skip_glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,
                                  const void *pointer);
int gl_skip_glVertexAttribDivisor(GLuint index, GLuint divisor);
#endif
