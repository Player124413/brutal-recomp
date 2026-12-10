package dev.brutal.recomp

import android.content.Context
import android.content.SharedPreferences

/**
 * What the launcher sets, and what it remembers.
 *
 * The defaults are the ones that make the game as fast as this port can make it on
 * a phone (see docs/android.md):
 *
 *  - the GL calls on their own thread: on the Switch that alone was worth 8 FPS
 *    (18-26 -> 26-30, docs/stand.md), because the driver works on one core while
 *    the game runs on another;
 *  - 960x540 for small phones, 1280x720 for the rest: the game is CPU bound in its
 *    GL calls, so the resolution is not the lever, but a smaller picture is never
 *    slower and the screen stretches it;
 *  - vertical sync on: 60 FPS tearing is worse than 60 FPS waiting.
 */
class Settings(context: Context) {

    private val prefs: SharedPreferences =
        context.getSharedPreferences("brutal", Context.MODE_PRIVATE)

    companion object {
        const val RES_AUTO = "auto"
        const val RES_540 = "960x540"
        const val RES_720 = "1280x720"
        const val RES_900 = "1600x900"
        const val RES_1080 = "1920x1080"

        val resolutions = listOf(RES_AUTO, RES_540, RES_720, RES_900, RES_1080)

        /* The translator in front of the driver: gl4es (the default, and the one with
           years of ports behind it) or the built-in one, which is the fallback if
           gl4es upsets a particular driver. */
        const val GL4ES = "gl4es"
        const val GL_BUILTIN = "builtin"
        val translators = listOf(GL4ES, GL_BUILTIN)

        /* Where gl4es draws: straight into the window, or into a buffer of its own
           that it blits at the end of the frame (LIBGL_FB). Which of the two is
           faster is a property of the driver, so it is a setting and not a guess. */
        const val FB_DEFAULT = "default"
        const val FB_BUFFER = "buffer"
        const val FB_FBO = "fbo"
        val frameBuffers = listOf(FB_DEFAULT, FB_BUFFER, FB_FBO)

        /* Texture size, the other lever on memory and fill rate: full, halved above
           512, or nothing above 256 (LIBGL_SHRINK). */
        const val TEX_FULL = "full"
        const val TEX_HALF = "half"
        const val TEX_SMALL = "small"
        val textureSizes = listOf(TEX_FULL, TEX_HALF, TEX_SMALL)
    }

    var resolution: String
        get() = prefs.getString("resolution", RES_AUTO) ?: RES_AUTO
        set(value) = prefs.edit().putString("resolution", value).apply()

    var glThread: Boolean
        get() = prefs.getBoolean("gl_thread", true)
        set(value) = prefs.edit().putBoolean("gl_thread", value).apply()

    var vsync: Boolean
        get() = prefs.getBoolean("vsync", true)
        set(value) = prefs.edit().putBoolean("vsync", value).apply()

    var stats: Boolean
        get() = prefs.getBoolean("stats", true)
        set(value) = prefs.edit().putBoolean("stats", value).apply()

    var fps: Boolean
        get() = prefs.getBoolean("fps", false)
        set(value) = prefs.edit().putBoolean("fps", value).apply()

    // ---------------------------------------------------------------- graphics
    // The defaults are the ones the port was measured with; every other setting is a
    // "try it if it is slow or wrong on this driver", not something that is needed.

    var translator: String
        get() = prefs.getString("translator", GL4ES) ?: GL4ES
        set(value) = prefs.edit().putString("translator", value).apply()

    var frameBuffer: String
        get() = prefs.getString("frame_buffer", FB_DEFAULT) ?: FB_DEFAULT
        set(value) = prefs.edit().putString("frame_buffer", value).apply()

    var textureSize: String
        get() = prefs.getString("texture_size", TEX_FULL) ?: TEX_FULL
        set(value) = prefs.edit().putString("texture_size", value).apply()

    /** Fog per vertex instead of per pixel: cheaper, and a little coarser. */
    var vertexFog: Boolean
        get() = prefs.getBoolean("vertex_fog", false)
        set(value) = prefs.edit().putBoolean("vertex_fog", value).apply()

    /** Off is the compatibility switch for drivers that lose geometry with buffers. */
    var vertexBuffers: Boolean
        get() = prefs.getBoolean("vertex_buffers", true)
        set(value) = prefs.edit().putBoolean("vertex_buffers", value).apply()

    /** The state filter in gl/cache.c: 11,400 of 29,000 calls per frame do not reach
     *  the driver because of it (docs/stand.md). Off is for finding a bug in it. */
    var stateCache: Boolean
        get() = prefs.getBoolean("state_cache", true)
        set(value) = prefs.edit().putBoolean("state_cache", value).apply()

    /** Off makes glGetError() say "no error" without asking the driver (LIBGL_NOERROR). */
    var glErrors: Boolean
        get() = prefs.getBoolean("gl_errors", true)
        set(value) = prefs.edit().putBoolean("gl_errors", value).apply()

    /**
     * gl4es writes every shader it converts, and the conversion's result, into the log
     * (LIBGL_DBGSHADERCONV): gigabytes of text over a session, and the only way to see
     * which line a driver rejected. Off unless a shader is the problem.
     */
    var dumpShaders: Boolean
        get() = prefs.getBoolean("dump_shaders", false)
        set(value) = prefs.edit().putBoolean("dump_shaders", value).apply()

    /** glFlush goes to the driver. Leaving it out was 15 FPS slower on the Switch. */
    var noFlush: Boolean
        get() = prefs.getBoolean("no_flush", false)
        set(value) = prefs.edit().putBoolean("no_flush", value).apply()

    /**
     * The graphics settings as the NAME=VALUE text the runtime reads: platform.c
     * puts each pair into the environment (env.c parses it), the same way it reads
     * gl_env.txt, and that file wins over this. Only what differs from the default
     * is sent, so the log stays readable.
     */
    fun switches(): String {
        val pairs = ArrayList<String>()
        if (translator == GL_BUILTIN) pairs.add("GL4ES=0")
        when (frameBuffer) {
            FB_BUFFER -> pairs.add("LIBGL_FB=1")
            FB_FBO -> pairs.add("LIBGL_FB=2")
        }
        when (textureSize) {
            TEX_HALF -> pairs.add("LIBGL_SHRINK=2")
            TEX_SMALL -> pairs.add("LIBGL_SHRINK=5")
        }
        if (vertexFog) pairs.add("LIBGL_VERTEXFOG=1")
        if (!vertexBuffers) pairs.add("LIBGL_USEVBO=0")
        if (!glErrors) pairs.add("LIBGL_NOERROR=1")
        if (!stateCache) pairs.add("GLCACHE=0")
        if (noFlush) pairs.add("NOFLUSH=1")
        if (dumpShaders) pairs.add("LIBGL_DBGSHADERCONV=15")
        return pairs.joinToString(";")
    }

    /**
     * The size the game draws at, for this screen.
     *
     * The game is told the size through RES (imports_sdl.c) and the buffer is
     * stretched over the view by the compositor, so the picture is never upscaled
     * twice and a smaller size really does cost less fill rate. The aspect is the
     * screen's, not 16:9: a 20:9 phone gets 1600x720, not a stretched 1280x720.
     *
     * The long side is capped at 1920, which is also the limit screen_size() checks.
     */
    fun resolutionFor(tier: Int, displayWidth: Int, displayHeight: Int): String {
        val longSide = maxOf(displayWidth, displayHeight)
        val shortSide = minOf(displayWidth, displayHeight)
        if (shortSide <= 0 || longSide <= 0) return RES_720
        val aspect = longSide.toFloat() / shortSide

        val wanted = when (resolution) {
            RES_540 -> 540
            RES_720 -> 720
            RES_900 -> 900
            RES_1080 -> 1080
            // auto: the game is CPU bound in its GL calls, so the picture is not
            // where the frames are; a small phone gets 540, the rest 720
            else -> if (tier >= 1) 720 else 540
        }
        var height = minOf(wanted, shortSide)
        var width = Math.round(height * aspect)
        if (width > 1920) {
            width = 1920
            height = Math.round(width / aspect)
        }
        return "${width}x${height}"
    }
}
