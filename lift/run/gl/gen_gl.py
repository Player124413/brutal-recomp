#!/usr/bin/env python3
"""Write the wrappers from the i386 calls of the game to the host OpenGL, from the
prototypes in the headers: gen_gl.py gl.h glext.h > wrappers.c"""
import re
import sys

# handwritten in real.c
SPECIAL = set("""glGetString glGetStringi glShaderSource glShaderSourceARB glMapBuffer glMapBufferARB
    glMapBufferRange glBufferData glBufferDataARB glBufferSubData glBufferSubDataARB glUnmapBuffer glUnmapBufferARB glFlushMappedBufferRange glFenceSync glClientWaitSync
    glWaitSync glDeleteSync glMultiDrawElements glMultiDrawElementsEXT glMultiDrawElementsBaseVertex
    glMapNamedBufferEXT glMapNamedBufferRangeEXT glUnmapNamedBufferEXT glFlushMappedNamedBufferRangeEXT
    glGetNamedBufferPointervEXT glGetBufferPointerv glGetBufferPointervARB glGetVertexAttribPointerv glGetVertexAttribPointervARB""".split())
# cache.c has a filter gl_skip_<name> for these (and for their ARB and EXT twins): a call which changes nothing is
# left out
FILTERS = set("""glActiveTexture glBindTexture glTexParameteri glUseProgram glUniform1i glUniform4fv glBindBuffer
    glBindVertexArray glEnableVertexAttribArray glDisableVertexAttribArray glVertexAttribPointer
    glVertexAttribDivisor""".split())
TWINS = {"glUseProgramObjectARB": "glUseProgram"}
# these change what the filters remember in ways the filters do not follow: everything is forgotten
RESET = re.compile(r"""gl(Delete(Textures|Buffers|Program|Object|VertexArrays)|LinkProgram|PopAttrib|PopClientAttrib
    |ClientAttribDefault|BindTextures|BindTextureUnit|BindMultiTexture|TexParameter|TextureParameter|MultiTexParameter
    |ProgramUniform|VertexAttrib[IL]Pointer|VertexAttrib[IL]?Format|VertexAttribBinding|BindVertexBuffer|\w*VertexArray
    |VertexBindingDivisor|UseProgramStages|BindProgramPipeline|ActiveShaderProgram|UseShaderProgram|ActiveProgram)""",
                   re.X)
# these change buffers without the copies of mapped buffers (real.c) following
BUFFERS = re.compile(r"""gl(CopyBufferSubData|BufferStorage|ClearBuffer(Sub)?Data|BeginTransformFeedback|ReadPixels
    |GetTexImage|GetCompressedTexImage|\w*NamedBuffer|InvalidateBuffer|BufferAddressRange
    |BufferParameter|FlushMappedNamedBuffer)""", re.X)
UNIFORM = re.compile(r"glUniform(\d|Matrix)")


# pointer arguments of these are offsets into the bound buffer (the game draws from buffers): the call can be queued
OFFSETS = set("""glDrawElements glDrawElementsInstanced glDrawRangeElements glDrawElementsBaseVertex
    glDrawElementsInstancedBaseVertex glDrawRangeElementsBaseVertex glVertexAttribPointer
    glVertexAttribIPointer""".split())


def queue(name, ret, args, slots, words):
    """How the render thread hands the call to the GL thread (thread.c)."""
    base = re.sub(r"(ARB|EXT)$", "", name)
    pointers = [i for i, a in enumerate(args) if a.startswith("gl_pointer(")]
    sync = f"gl_sync(run_{name}, c);"
    if base == "glCheckFramebufferStatus":
        # the game asks about 40 times a frame and would wait for the GL thread every time: it is told
        # "complete", and the GL thread reports it if that was wrong
        return "gl_async(gl_framebuffer_later, c, 1); RET(0x8CD5);"
    if ret != "void" or base == "glFinish" or len(pointers) > 1:
        return sync
    if not pointers:
        return f"gl_async(run_{name}, c, {words});"
    k = slots[pointers[0]]
    if base in OFFSETS:
        return f"if (A({k}) < 0x08000000u) gl_async(run_{name}, c, {words}); else {sync}"
    unit = None  # small arrays are copied into the queue: count and bytes per element
    m = re.fullmatch(r"glUniform([1-4])(f|i|ui)v", base)
    if m:
        unit = ("A(1)", 4 * int(m.group(1)))
    m = re.fullmatch(r"glUniformMatrix([2-4])(?:x([2-4]))?fv", base)
    if m:
        unit = ("A(1)", 4 * int(m.group(1)) * int(m.group(2) or m.group(1)))
    if base == "glDrawBuffers":
        unit = ("A(0)", 4)
    if unit:
        return f"gl_async_copy(run_{name}, c, {words}, {k}, {unit[0]}, {unit[1]});"
    return sync


def filter_of(name):
    base = TWINS.get(name) or re.sub(r"(ARB|EXT)$", "", name)
    return base if base in FILTERS else None


WIDE = {"GLint64", "GLuint64", "GLint64EXT", "GLuint64EXT"}
SIGNED = {"GLintptr", "GLsizeiptr", "GLintptrARB", "GLsizeiptrARB", "GLvdpauSurfaceNV"}
OPAQUE = ("PROC", "GLeglImageOES", "GLeglClientBufferEXT", "GLsync")


def argument(param, slot):
    """-> (C expression, slots used), None if it cannot be translated"""
    if "*" in param or "[" in param:
        if param.count("*") + param.count("[") > 1:
            return None  # arrays of pointers have a different layout
        return f"gl_pointer(A({slot}))", 1
    kind = [w for w in param.split() if w != "const"][0]
    if "PROC" in kind or kind in OPAQUE:
        return None
    if kind in ("GLdouble", "GLclampd"):
        return f"F64({slot})", 2
    if kind in WIDE:
        return f"rd64(c->sp.e + 4 + 4 * ({slot}))", 2
    if kind in ("GLfloat", "GLclampf"):
        return f"F32({slot})", 1
    if kind in SIGNED:
        return f"(s32)A({slot})", 1
    return f"A({slot})", 1


text = "".join(open(p).read() for p in sys.argv[1:])
prototypes = {}
for ret, name, params in re.findall(r"\bGLAPI\s+([^;()]*?)\s*\b(?:GLAPIENTRY|APIENTRY)\s+(gl\w+)\s*\(([^;]*?)\)\s*;",
                                    text):
    prototypes.setdefault(name, (" ".join(ret.split()), " ".join(params.split())))

print('/* Generated by gen_gl.py. */\n#include "real.h"\n'
      'enum { EXTRA = 64 };\nstatic GlProf gl_prof[4096 + EXTRA];')
skipped = 0
emitted = []
for name, (ret, params) in sorted(prototypes.items()):
    if name in SPECIAL:
        continue
    args, slots, slot, ok = [], [], 0, "*" not in ret and "GLsync" not in ret and "PROC" not in ret
    for p in [] if params in ("", "void") else params.split(","):
        a = argument(p.strip(), slot)
        if not a:
            ok = False
            break
        args.append(a[0])
        slots.append(slot)
        slot += a[1]
    if not ok:
        skipped += 1
        continue
    call = f"fp({', '.join(args)})"
    if ret == "void":
        body = f"{call};"
    elif ret in WIDE:
        body = f"RET64({call});"
    else:
        body = f"RET({call});"
    if re.match(r"gl(Multi)?Draw(?!Buffer)", name):
        body = f"__atomic_add_fetch(&draw_calls, 1, __ATOMIC_RELAXED); if (!gl_drawing) return; {body}"
    i = len(emitted)
    emitted.append(name)
    before = ""
    if filter_of(name):
        before = f"if (gl_cache && gl_skip_{filter_of(name)}({', '.join(args)})) {{ prof_->skipped++; return; }} "
    elif UNIFORM.match(name):
        # (location, values...) sets one uniform, (location, count, ...) count of them
        count = args[1] if re.sub(r"(ARB|EXT)$", "", name).endswith("v") else "1"
        before = f"gl_cache_uniforms({args[0]}, {count}); "
    elif RESET.match(name) and not re.match(r"gl(Get|Is)", name):
        before = "gl_cache_reset(); "
    if name == "glFlush":  # NOFLUSH=1: the game flushes several times a frame, each one a trip to the kernel
        before = "if (gl_no_flush) return; "
    if BUFFERS.match(name):
        before += "gl_buffers_changed(); "
    if name in ("glDeleteBuffers", "glDeleteBuffersARB"):  # the numbers will be given to new buffers
        before += f"gl_buffers_deleted({args[0]}, {args[1]}); "
    print(f'static void run_{name}(Cpu *c) {{ (void)c; GL_RUN_TIMED(&gl_prof[{i}]); REAL({name}); {body} if (gl_check) gl_checked("{name}"); }}')
    print(f'IMP({name}) {{ GL_TIMED(&gl_prof[{i}]); {before}'
          f'if (gl_queue) {{ {queue(name, ret, args, slots, slot)} return; }} run_{name}(c); }}')
assert len(emitted) <= 4096
print(f"enum {{ GENERATED = {len(emitted)} }};")
print("static const char *gl_names[GENERATED + EXTRA] = {" + ", ".join(f'"{n}"' for n in emitted) + "};")
print("""static unsigned extras;
GlProf *gl_prof_extra(const char *name) {
    static GlProf spare;
    unsigned i = __atomic_fetch_add(&extras, 1, __ATOMIC_RELAXED);
    if (i >= EXTRA) return &spare;
    gl_names[GENERATED + i] = name;
    return &gl_prof[GENERATED + i];
}
/* STATS: the GL functions called most often since the last report and how many of the calls the cache left out;
   with GLTIME=1 also those which took the most wall time */
void gl_profile_report(unsigned frames) {
    unsigned n = GENERATED + (extras < EXTRA ? extras : EXTRA);
    unsigned long long calls = 0, left_out = 0;
    for (unsigned i = 0; i < n; i++) { calls += gl_prof[i].calls; left_out += gl_prof[i].skipped; }
    fprintf(stderr, "gl: %.0f calls per frame, %.0f of them left out\\n", (double)calls / frames, (double)left_out / frames);
    gl_cache_report();
    gl_map_report(frames);
    gl_thread_report(frames);
    if (gl_queue) /* the time on the GL thread, where there is one (the handwritten wrappers measure there anyway) */
        for (unsigned i = 0; i < n; i++) if (gl_prof[i].run_ns) gl_prof[i].ns = gl_prof[i].run_ns;
    for (int k = 0; k < (gl_queue ? 16 : 8); k++) {
        int best = -1;
        for (unsigned i = 0; i < n; i++)
            if (gl_prof[i].ns && (best < 0 || gl_prof[i].ns > gl_prof[best].ns)) best = i;
        if (best < 0 || gl_prof[best].ns < 100000ull * frames) break; /* under 0.1 ms per frame */
        fprintf(stderr, "gl time: %s %.2f ms per frame, %.1f calls passed on, %.1f us each\\n", gl_names[best],
                gl_prof[best].ns * 1e-6 / frames, (double)(gl_prof[best].calls - gl_prof[best].skipped) / frames,
                gl_prof[best].ns * 1e-3 / (gl_prof[best].calls - gl_prof[best].skipped + 1));
        gl_prof[best].ns = 0;
    }
    for (int k = 0; k < (getenv("GLALL") ? 4096 : 24); k++) {
        int best = -1;
        for (unsigned i = 0; i < n; i++)
            if (gl_prof[i].calls && (best < 0 || gl_prof[i].calls > gl_prof[best].calls)) best = i;
        if (best < 0 || (gl_prof[best].calls < 2ull * frames && !getenv("GLALL"))) break; /* under 2 per frame */
        fprintf(stderr, "gl calls: %s %.1f per frame, %.1f left out\\n", gl_names[best],
                (double)gl_prof[best].calls / frames, (double)gl_prof[best].skipped / frames);
        gl_prof[best].calls = 0;
    }
    for (unsigned i = 0; i < n; i++) gl_prof[i].ns = gl_prof[i].calls = gl_prof[i].skipped = gl_prof[i].run_ns = 0;
}""")
print(f"{len(prototypes)} prototypes, {skipped} not translated", file=sys.stderr)
