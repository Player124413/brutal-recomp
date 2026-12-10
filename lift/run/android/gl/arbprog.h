/* ARB_vertex_program / ARB_fragment_program (GL_ARB_..._program) into GLSL ES 3.00.

   The game calls glProgramStringARB (see docs/importe.md), which no GLES driver
   has: OpenGL ES dropped assembly programs entirely. The programs the game uses
   are small (a handful of instructions); this translates the instruction set they
   need and refuses the rest with a message instead of drawing garbage.

   Supported: PARAM/TEMP/ATTRIB/OUTPUT/ALIAS declarations and the arithmetic ops
   MOV MUL ADD MAD SUB DP3 DP4 RSQ RCP MIN MAX ABS FRC FLR FRC POW LOG EX2 LIT SLT
   SGE SGT XPD NRM KIL and TEX (fragment). Absolute value and the -/+ sign of a
   source operand, swizzles (.xyzw, .rgba, .stpq) and the write mask are handled;
   a uniform/named parameter becomes a uniform array, so the game's glProgramLocal
   /glProgramEnvParameter4* calls keep working.

   PRECISION: ARB programs are scalar per component; GLSL is too, so the mapping
   is direct. There is one exception: 'KIL' becomes 'discard', which is fine in ES.

   vertex program:  result.position, result.color, result.texcoord[n] -> outputs
   fragment program: result.color, result.depth, result.texcoord[n] -> outputs */
#ifndef ARBPROG_H
#define ARBPROG_H
#include <stddef.h>

enum { ARB_VERTEX = 0, ARB_FRAGMENT = 1 };

typedef struct {
    int fatal;
    int instructions;   /* how many opcodes were translated */
    char error[256];
    char notes[1024];
} ArbResult;

/* Source declarations the host has to feed with values: named parameters. */
typedef struct {
    char name[64][32];
    int count;
} ArbParams;

/* Translate an ARB program. *params gets the named parameters in declaration
   order; the host binds glProgramLocalParameter4fv(i) / glProgramEnvParameter4fv
   to the uniform array of the same index. Returns a malloc'd GLSL ES 3.00 source
   (fragment sources get the same alpha test wrapper as the GLSL translator). */
char *arb_program_to_glsl_es(int stage, const char *source, const char *name, ArbResult *out, ArbParams *params);
void arb_free(char *text);

#endif
