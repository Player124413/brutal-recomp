/* Texture formats on Android: what the desktop formats the game asks for become on
   OpenGL ES 3.00, and the one case where the data has to be converted (S3TC/DXT,
   which GLES does not have at all).

   This answers the ETC2 question directly: the game's own data is not stored in a
   GPU compressed format (the dfpf containers hold the textures as they are, see
   docs/formats.md), it uploads them as RGBA/other pixel data. ETC2 is mandatory in
   GLES 3.00, so every phone has it, but nothing in the port *needs* it. If the
   upload path turns out to use S3TC (GL_COMPRESSED_*_DXT*: the desktop path can,
   Mesa decodes or passes it on), the data must be decoded here: we have no DXT on
   GLES. ETC2 encoding would be the memory-cheap alternative; decoding to RGBA is
   the correct one and is what is implemented (the log says when it happens, and
   how many bytes that costs). */
#ifndef FORMATS_H
#define FORMATS_H
#include <stdint.h>

/* The GL enums used here are spelled out as numbers so that this file needs no GL
   headers and can be tested on the host. */
enum {
    FMT_GL_ALPHA = 0x1906,
    FMT_GL_RGB = 0x1907,
    FMT_GL_RGBA = 0x1908,
    FMT_GL_LUMINANCE = 0x1909,
    FMT_GL_LUMINANCE_ALPHA = 0x190A,
    FMT_GL_BGRA = 0x80E1,
    FMT_GL_RGBA8 = 0x8058,
    FMT_GL_RGB8 = 0x8051,
    FMT_GL_R8 = 0x8229,
    FMT_GL_RG8 = 0x822B,
    FMT_GL_BGRA8_EXT = 0x93A1,
    FMT_GL_UNSIGNED_BYTE = 0x1401,
    FMT_GL_UNSIGNED_SHORT_5_6_5 = 0x8363,
    FMT_GL_UNSIGNED_SHORT_4_4_4_4 = 0x8033,
    FMT_GL_UNSIGNED_SHORT_5_5_5_1 = 0x8034,
    FMT_GL_UNSIGNED_INT_8_8_8_8 = 0x8035,
    FMT_GL_UNSIGNED_INT_8_8_8_8_REV = 0x8367
};

enum {
    TEX_PASS,        /* the driver takes it as it is */
    TEX_TRANSCODE,   /* S3TC / DXT: decode to RGBA8 before uploading */
    TEX_SWIZZLE,     /* the bytes are right, the channels are in another order (BGRA) */
    TEX_UNSUPPORTED  /* something the port has never seen: the caller logs and drops it */
};

enum { DXT_NONE = 0, DXT1 = 1, DXT3 = 3, DXT5 = 5 };

typedef struct {
    int verdict;
    unsigned internal;  /* what to call glTexImage2D with (0: no upload, see verdict) */
    unsigned format;
    unsigned type;
    int dxt;            /* the S3TC variant, when verdict == TEX_TRANSCODE */
    const char *why;    /* for the log */
} TexPlan;

/* Decide what to do with one texture upload. compressed_size > 0 means the game
   passed glCompressedTexImage2D. */
TexPlan tex_plan(unsigned internal, unsigned format, unsigned type, unsigned compressed_size);

/* Decode one DXT image (already the right mip level) into RGBA8. Returns 0 on
   success, -1 if the format or the size is wrong. dst needs w*h*4 bytes. */
int dxt_decode(int kind, const uint8_t *src, unsigned w, unsigned h, uint8_t *dst);

/* BGRA -> RGBA in place (or to another buffer). */
void bgra_to_rgba(uint8_t *dst, const uint8_t *src, unsigned pixels);

#endif
