package dev.brutal.recomp

import android.view.Surface

/**
 * The C side (lift/run/android/jni.c). Everything the game needs from Kotlin comes
 * through here, and nothing is called from more than one thread:
 *
 *  - [configure] and [start] from the UI thread before the game runs,
 *  - [surface] from the UI thread, whenever the window appears or goes away,
 *  - [pad] from the UI thread, once per touch event (not once per frame),
 *  - [deviceInfo] once, for the launcher's text.
 */
object NativeGame {

    init {
        System.loadLibrary("brutal")
    }

    private external fun configure(
        root: String,
        bin: String,
        logPath: String,
        cache: String,
        displayWidth: Int,
        displayHeight: Int,
        refresh: Int,
        resolution: String,
        glThread: Boolean,
        vsync: Boolean,
        stats: Boolean,
        fps: Boolean,
        switches: String,
    )

    private external fun start(): Boolean
    private external fun surface(surface: Surface?)
    private external fun stop()
    private external fun running(): Boolean
    private external fun pad(buttons: Int, lx: Int, ly: Int, rx: Int, ry: Int, lt: Int, rt: Int)
    private external fun padExternal(connected: Boolean, buttons: Int, lx: Int, ly: Int, rx: Int, ry: Int, lt: Int, rt: Int)
    private external fun quit()
    private external fun deviceInfo(): String
    private external fun fps(): Int
    private external fun volume(value: Float)

    /** A description of the phone, as the runtime sees it, for the launcher. */
    data class Device(
        val name: String,
        val cores: Int,
        val maxGhz: Int,
        val memoryMb: Int,
        val tier: Int,
    )

    fun device(): Device {
        return try {
            val parts = deviceInfo().split('|')
            Device(
                name = parts.getOrElse(0) { "Android" },
                cores = parts.getOrElse(1) { "0" }.toIntOrNull() ?: 0,
                maxGhz = parts.getOrElse(2) { "0" }.toIntOrNull() ?: 0,
                memoryMb = parts.getOrElse(3) { "0" }.toLongOrNull()?.toInt() ?: 0,
                tier = parts.getOrElse(4) { "0" }.toIntOrNull() ?: 0,
            )
        } catch (e: Throwable) {
            Device("Android", 0, 0, 0, 0)
        }
    }

    fun prepare(
        paths: GamePaths,
        settings: Settings,
        displayWidth: Int,
        displayHeight: Int,
        refresh: Int,
        resolution: String,
    ) {
        configure(
            root = paths.root.absolutePath,
            bin = paths.executable.absolutePath,
            logPath = paths.log.absolutePath,
            cache = paths.cache.absolutePath,
            displayWidth = displayWidth,
            displayHeight = displayHeight,
            refresh = refresh,
            resolution = resolution,
            glThread = settings.glThread,
            vsync = settings.vsync,
            stats = settings.stats,
            fps = settings.fps,
            switches = settings.switches(),
        )
    }

    fun begin(): Boolean = start()
    fun setSurface(surface: Surface?) = surface(surface)
    fun stopGame() = stop()
    fun isRunning(): Boolean = running()
    fun quitGame() = quit()

    /** The last whole second's frames, for the overlay's counter. */
    fun framesPerSecond(): Int = try { fps() } catch (e: Throwable) { 0 }

    fun setVolume(value: Float) = volume(value)

    /** buttons: bit i is SDL_GameControllerButton i; axes in thousandths (-1000..1000). */
    fun setPad(buttons: Int, lx: Int, ly: Int, rx: Int, ry: Int, lt: Int, rt: Int) =
        pad(buttons, lx, ly, rx, ry, lt, rt)

    fun setPhysicalPad(connected: Boolean, buttons: Int, lx: Int, ly: Int, rx: Int, ry: Int, lt: Int, rt: Int) =
        padExternal(connected, buttons, lx, ly, rx, ry, lt, rt)
}

/** The SDL_GameControllerButton numbers the game was written for. */
object PadButton {
    const val A = 0
    const val B = 1
    const val X = 2
    const val Y = 3
    const val BACK = 4
    const val GUIDE = 5
    const val START = 6
    const val LEFT_STICK = 7
    const val RIGHT_STICK = 8
    const val LEFT_SHOULDER = 9
    const val RIGHT_SHOULDER = 10
    const val DPAD_UP = 11
    const val DPAD_DOWN = 12
    const val DPAD_LEFT = 13
    const val DPAD_RIGHT = 14
}
