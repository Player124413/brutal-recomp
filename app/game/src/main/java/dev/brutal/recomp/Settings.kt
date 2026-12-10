package dev.brutal.recomp

import android.content.Context
import android.content.SharedPreferences

/**
 * What the launcher sets, and what it remembers.
 *
 * The defaults are the ones that make the game as fast as this port can make it on
 * a phone (see docs/android.ru.md):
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
