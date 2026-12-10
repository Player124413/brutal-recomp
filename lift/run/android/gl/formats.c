/* formats.c: see formats.h. Plain C, tested by test/formats_test.c. */
#include <string.h>
#include "formats.h"

/* S3TC/DXT internal formats the desktop build can see. Mesa has them; GLES never. */
static int dxt_of(unsigned internal) {
    switch (internal) {
    case 0x83F0: return DXT1; /* COMPRESSED_RGB_S3TC_DXT1_EXT */
    case 0x83F1: return DXT1; /* COMPRESSED_RGBA_S3TC_DXT1_EXT */
    case 0x83F2: return DXT3; /* COMPRESSED_RGBA_S3TC_DXT3_EXT */
    case 0x83F3: return DXT5; /* COMPRESSED_RGBA_S3TC_DXT5_EXT */
    /* the generic desktop names for the same thing */
    case 0x86B0: return DXT1; /* COMPRESSED_RGB */
    case 0x86B1: return DXT1; /* COMPRESSED_RGBA */
    case 0x86B2: return DXT3;
    case 0x86B3: return DXT5;
    default: return DXT_NONE;
    }
}

TexPlan tex_plan(unsigned internal, unsigned format, unsigned type, unsigned compressed_size) {
    TexPlan p = {TEX_PASS, internal, format, type, DXT_NONE, "as it is"};
    int dxt = dxt_of(internal);
    if (dxt) {
        p.verdict = TEX_TRANSCODE;
        p.internal = FMT_GL_RGBA8;
        p.format = FMT_GL_RGBA;
        p.type = FMT_GL_UNSIGNED_BYTE;
        p.dxt = dxt;
        p.why = "S3TC is not in GLES: decoded to RGBA8";
        return p;
    }
    if (compressed_size) { /* any other compressed format: GLES has only ETC/ASTC */
        p.verdict = TEX_UNSUPPORTED;
        p.why = "compressed format that GLES 3.00 does not have";
        return p;
    }
    if (format == FMT_GL_BGRA) {
        if (type == FMT_GL_UNSIGNED_INT_8_8_8_8_REV || type == FMT_GL_UNSIGNED_INT_8_8_8_8 ||
            type == FMT_GL_UNSIGNED_BYTE) {
            /* EXT_texture_format_BGRA8888 exists on nearly every device, but the
               internal format is the one that matters; keep the plan explicit so
               that the caller can use the extension where it is present */
            p.verdict = TEX_SWIZZLE;
            p.internal = FMT_GL_RGBA8;
            p.format = FMT_GL_RGBA;
            p.type = FMT_GL_UNSIGNED_BYTE;
            p.why = "BGRA reordered to RGBA";
            return p;
        }
        p.verdict = TEX_UNSUPPORTED;
        p.why = "BGRA with an unusual type";
        return p;
    }
    /* legacy one and two channel formats: GLES 3.00 still has them (legacy sized
       formats), and so does every driver; they sample as (l,l,l,1) etc. */
    if (internal == FMT_GL_LUMINANCE || internal == FMT_GL_LUMINANCE_ALPHA || internal == FMT_GL_ALPHA) return p;
    /* 565 / 4444 / 5551 as an internal format: the *type* carries the packing, the
       internal format must be a sized one */
    if (internal == 0x8057 /* RGB565 */) { p.internal = FMT_GL_RGB; p.why = "RGB565 -> RGB8"; return p; }
    if (internal == 0x8056 /* RGBA4 */) { p.internal = FMT_GL_RGBA; p.why = "RGBA4 -> RGBA8"; return p; }
    if (internal == 0x8055 /* RGB5_A1 */) { p.internal = FMT_GL_RGBA; p.why = "RGB5_A1 -> RGBA8"; return p; }
    if (internal == FMT_GL_RGBA && type == FMT_GL_UNSIGNED_INT_8_8_8_8_REV) {
        p.internal = FMT_GL_RGBA8;
        p.why = "unsized RGBA with 8_8_8_8_REV: sized RGBA8";
        return p;
    }
    if (internal == FMT_GL_RGB && type == FMT_GL_UNSIGNED_SHORT_5_6_5) {
        p.internal = FMT_GL_RGB;
        p.why = "RGB with 565 data";
        return p;
    }
    return p;
}

/* ---- DXT decoding ---- */
static void rgb565(unsigned c, uint8_t *out) {
    unsigned r = (c >> 11) & 0x1f, g = (c >> 5) & 0x3f, b = c & 0x1f;
    out[0] = (uint8_t)((r << 3) | (r >> 2));
    out[1] = (uint8_t)((g << 2) | (g >> 4));
    out[2] = (uint8_t)((b << 3) | (b >> 2));
}

static void color_block(const uint8_t *src, uint8_t *dst, unsigned w, unsigned h, unsigned stride,
                        int four_color_only, int with_alpha) {
    unsigned c0 = (unsigned)src[0] | (unsigned)src[1] << 8;
    unsigned c1 = (unsigned)src[2] | (unsigned)src[3] << 8;
    uint8_t colors[4][4];
    rgb565((unsigned short)c0, colors[0]); colors[0][3] = 255;
    rgb565((unsigned short)c1, colors[1]); colors[1][3] = 255;
    if (c0 > c1 || four_color_only) {
        for (int k = 0; k < 3; k++) {
            colors[2][k] = (uint8_t)((2 * colors[0][k] + colors[1][k]) / 3);
            colors[3][k] = (uint8_t)((colors[0][k] + 2 * colors[1][k]) / 3);
        }
        colors[2][3] = colors[3][3] = 255;
    } else {
        for (int k = 0; k < 3; k++) colors[2][k] = (uint8_t)((colors[0][k] + colors[1][k]) / 2);
        colors[2][3] = 255;
        colors[3][0] = colors[3][1] = colors[3][2] = colors[3][3] = 0;
    }
    uint32_t bits = (uint32_t)src[4] | (uint32_t)src[5] << 8 | (uint32_t)src[6] << 16 | (uint32_t)src[7] << 24;
    for (unsigned y = 0; y < 4; y++)
        for (unsigned x = 0; x < 4; x++) {
            if (x >= w || y >= h) continue;
            unsigned idx = (bits >> (2 * (4 * y + x))) & 3;
            memcpy(dst + y * stride + x * 4, colors[idx], with_alpha ? 4 : 3); /* DXT3/5 keep the alpha */
        }
}

static void alpha_dxt3(const uint8_t *src, uint8_t *dst, unsigned w, unsigned h, unsigned stride) {
    for (unsigned y = 0; y < 4; y++)
        for (unsigned x = 0; x < 4; x++) {
            if (x >= w || y >= h) continue;
            unsigned a = (src[(y * 4 + x) / 2] >> ((x & 1) * 4)) & 0xf;
            dst[y * stride + x * 4 + 3] = (uint8_t)(a * 17);
        }
}

static void alpha_dxt5(const uint8_t *src, uint8_t *dst, unsigned w, unsigned h, unsigned stride) {
    unsigned a0 = src[0], a1 = src[1];
    uint8_t table[8];
    table[0] = (uint8_t)a0;
    table[1] = (uint8_t)a1;
    if (a0 > a1) {
        for (int i = 0; i < 6; i++) table[2 + i] = (uint8_t)(((6 - i) * a0 + (1 + i) * a1) / 7);
    } else {
        for (int i = 0; i < 4; i++) table[2 + i] = (uint8_t)(((4 - i) * a0 + (1 + i) * a1) / 5);
        table[6] = 0;
        table[7] = 255;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++) bits |= (uint64_t)src[2 + i] << (8 * i);
    for (unsigned y = 0; y < 4; y++)
        for (unsigned x = 0; x < 4; x++) {
            if (x >= w || y >= h) continue;
            unsigned idx = (unsigned)((bits >> (3 * (4 * y + x))) & 7);
            dst[y * stride + x * 4 + 3] = table[idx];
        }
}

int dxt_decode(int kind, const uint8_t *src, unsigned w, unsigned h, uint8_t *dst) {
    if (!src || !dst || !w || !h) return -1;
    if (kind != DXT1 && kind != DXT3 && kind != DXT5) return -1;
    unsigned bw = (w + 3) / 4, bh = (h + 3) / 4;
    size_t block = kind == DXT1 ? 8 : 16;
    for (unsigned by = 0; by < bh; by++)
        for (unsigned bx = 0; bx < bw; bx++) {
            const uint8_t *s = src + (size_t)(by * bw + bx) * block;
            unsigned x = bx * 4, y = by * 4;
            if (kind != DXT1) {
                if (kind == DXT3) alpha_dxt3(s, dst + y * w * 4 + x * 4, w - x < 4 ? w - x : 4, h - y < 4 ? h - y : 4, w * 4);
                else alpha_dxt5(s, dst + y * w * 4 + x * 4, w - x < 4 ? w - x : 4, h - y < 4 ? h - y : 4, w * 4);
                s += 8;
            }
            color_block(s, dst + y * w * 4 + x * 4, w - x < 4 ? w - x : 4, h - y < 4 ? h - y : 4, w * 4,
                        kind != DXT1, kind == DXT1);
        }
    return 0;
}

void bgra_to_rgba(uint8_t *dst, const uint8_t *src, unsigned pixels) {
    for (unsigned i = 0; i < pixels; i++) {
        uint8_t b = src[4 * i], g = src[4 * i + 1], r = src[4 * i + 2], a = src[4 * i + 3];
        dst[4 * i] = r; dst[4 * i + 1] = g; dst[4 * i + 2] = b; dst[4 * i + 3] = a;
    }
}
