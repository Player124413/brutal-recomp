package dev.brutal.recomp

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.WindowManager
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import android.util.Log

/**
 * The game, with the touch pad on top of it.
 *
 * The picture comes from the game's own GL thread through a SurfaceView, so the
 * GPU and the game's thread never wait for the UI thread: the overlay only draws
 * when a finger moves, and the UI thread only wakes up for touch events and for the
 * counter once a second.
 *
 * A real controller is handled here too (Android delivers it as key and motion
 * events) and the runtime gives it priority over the touch pad (input.c).
 */
class GameActivity : Activity(), SurfaceHolder.Callback {

    companion object {
        const val EXTRA_RESOLUTION = "resolution"
        const val EXTRA_GL_THREAD = "gl_thread"
        const val EXTRA_VSYNC = "vsync"
        private const val TAG = "brutal-activity"
    }

    private lateinit var paths: GamePaths
    private lateinit var settings: Settings
    private lateinit var surfaceView: SurfaceView
    private lateinit var overlay: TouchControlsView
    private lateinit var fpsText: TextView
    private lateinit var pausePanel: LinearLayout

    private lateinit var gamepad: GamepadInput
    private val handler = Handler(Looper.getMainLooper())
    private var startedOnce = false
    private var pausedByUs = false

    private val fpsTick = object : Runnable {
        override fun run() {
            if (!settings.fps) {
                fpsText.visibility = View.GONE
                return
            }
            fpsText.visibility = View.VISIBLE
            fpsText.text = getString(R.string.fps_format, NativeGame.framesPerSecond())
            handler.postDelayed(this, 1000)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        paths = GamePaths(this)
        settings = Settings(this)

        // The launcher may have overridden the settings for this run only.
        intent.getStringExtra(EXTRA_RESOLUTION)?.let { settings.resolution = it }
        if (intent.hasExtra(EXTRA_GL_THREAD)) settings.glThread = intent.getBooleanExtra(EXTRA_GL_THREAD, true)
        if (intent.hasExtra(EXTRA_VSYNC)) settings.vsync = intent.getBooleanExtra(EXTRA_VSYNC, true)

        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.setSustainedPerformanceMode(true)

        surfaceView = SurfaceView(this)
        surfaceView.holder.addCallback(this)
        surfaceView.setZOrderMediaOverlay(false)

        overlay = TouchControlsView(this)
        overlay.layout = ControlLayout.load(paths.controls)

        fpsText = TextView(this).apply {
            setTextColor(0xFFEDE6DE.toInt())
            textSize = 14f
            setPadding(24, 12, 24, 12)
            visibility = View.GONE
        }

        pausePanel = buildPausePanel()

        val root = FrameLayout(this)
        root.addView(surfaceView, FrameLayout.LayoutParams(-1, -1))
        root.addView(overlay, FrameLayout.LayoutParams(-1, -1))
        root.addView(fpsText, FrameLayout.LayoutParams(-2, -2).apply { gravity = android.view.Gravity.TOP or android.view.Gravity.START })
        root.addView(pausePanel, FrameLayout.LayoutParams(-1, -1))
        root.isFocusableInTouchMode = true
        root.requestFocus()
        setContentView(root)

        gamepad = GamepadInput()
        hideSystemUi()
    }

    // ------------------------------------------------------------ the surface

    override fun surfaceCreated(holder: SurfaceHolder) {
        startGameIfNeeded(holder.surface)
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        NativeGame.setSurface(holder.surface)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        // The EGL layer drops the surface and parks the game until a new one appears
        // (gl/egl_android.c, window.c): nothing is torn down, nothing is lost.
        NativeGame.setSurface(null)
    }

    @Suppress("DEPRECATION") // getRealMetrics: the size the display really has, cutouts and all
    private fun startGameIfNeeded(surface: Surface) {
        if (!startedOnce) {
            val display = windowManager.defaultDisplay
            val metrics = android.util.DisplayMetrics()
            display.getRealMetrics(metrics)
            val resolution = settings.resolutionFor(
                tier = NativeGame.device().tier,
                displayWidth = metrics.widthPixels,
                displayHeight = metrics.heightPixels,
            )

            paths.ensureDirectories()
            if (!paths.isReady()) {
                Log.e(TAG, "game data missing: ${paths.missing()}")
                finish()
                return
            }
            NativeGame.prepare(
                paths, settings, metrics.widthPixels, metrics.heightPixels,
                (display.refreshRate + 0.5f).toInt(), resolution,
            )
            startedOnce = true
            if (!NativeGame.begin()) {
                Log.e(TAG, "the game did not start")
            }
        }
        NativeGame.setSurface(surface)
    }

    // ------------------------------------------------------------ life cycle

    override fun onResume() {
        super.onResume()
        hideSystemUi()
        overlay.layout = ControlLayout.load(paths.controls)
        if (pausedByUs && startedOnce) {
            // the game keeps running without a surface: nothing to resume but the input
            pausedByUs = false
        }
        if (settings.fps) {
            handler.removeCallbacks(fpsTick)
            handler.post(fpsTick)
        }
    }

    override fun onPause() {
        super.onPause()
        handler.removeCallbacks(fpsTick)
        overlay.releaseTouches()
        gamepad.release()
        NativeGame.setPad(0, 0, 0, 0, 0, 0, 0)
        // Opening the game's own pause menu is the one thing this side can do that
        // the game understands; without a surface the game is parked anyway.
        if (startedOnce && NativeGame.isRunning() && !isFinishing) {
            tapStart()
            pausedByUs = true
        }
    }

    override fun onDestroy() {
        super.onDestroy()
        NativeGame.setSurface(null)
        if (isFinishing && !isChangingConfigurations) {
            NativeGame.stopGame()
        }
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) hideSystemUi()
    }

    private fun hideSystemUi() {
        window.decorView.systemUiVisibility =
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
                View.SYSTEM_UI_FLAG_FULLSCREEN or
                View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE or
                View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or
                View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
    }

    // ------------------------------------------------------------ the pause panel

    private fun buildPausePanel(): LinearLayout {
        val panel = LinearLayout(this)
        panel.orientation = LinearLayout.VERTICAL
        panel.setBackgroundColor(0xE6120E0C.toInt())
        panel.gravity = android.view.Gravity.CENTER
        panel.visibility = View.GONE

        val title = TextView(this)
        title.text = getString(R.string.paused)
        title.setTextColor(0xFFEDE6DE.toInt())
        title.textSize = 26f
        title.setPadding(0, 0, 0, 32)
        panel.addView(title)

        fun add(labelRes: Int, action: () -> Unit) {
            val b = Button(this)
            b.text = getString(labelRes)
            b.setOnClickListener { action() }
            panel.addView(b, LinearLayout.LayoutParams(560, -2).apply { topMargin = 18 })
        }

        add(R.string.play) {
            panel.visibility = View.GONE
            hideSystemUi()
        }
        add(R.string.controls) {
            saveOverlay()
            startActivity(Intent(this, ControlsEditorActivity::class.java))
        }
        add(R.string.quit) {
            NativeGame.stopGame()
            finishAndRemoveTask()
        }
        return panel
    }

    private fun saveOverlay() {
        overlay.layout.save(paths.controls)
    }

    private fun showPausePanel() {
        pausePanel.visibility = View.VISIBLE
        NativeGame.setPad(0, 0, 0, 0, 0, 0, 0)
    }

    // ------------------------------------------------------------ input

    private fun tapStart() {
        val bit = 1 shl PadButton.START
        NativeGame.setPad(bit, 0, 0, 0, 0, 0, 0)
        handler.postDelayed({ NativeGame.setPad(0, 0, 0, 0, 0, 0, 0) }, 120)
    }

    override fun onBackPressed() {
        if (pausePanel.visibility == View.VISIBLE) {
            pausePanel.visibility = View.GONE
            hideSystemUi()
            return
        }
        showPausePanel()
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode == KeyEvent.KEYCODE_BACK) return false // the system/D-pad path
        if (gamepad.keyDown(keyCode)) {
            gamepad.push()
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    override fun onKeyUp(keyCode: Int, event: KeyEvent): Boolean {
        if (gamepad.keyUp(keyCode)) {
            gamepad.push()
            return true
        }
        return super.onKeyUp(keyCode, event)
    }

    override fun onGenericMotionEvent(event: MotionEvent): Boolean {
        // (the parentheses matter: `and` binds tighter than `==` in Kotlin)
        val source = event.source
        if ((source and android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK ||
            (source and android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
        ) {
            if (event.action == MotionEvent.ACTION_MOVE) {
                if (gamepad.motion(event)) {
                    gamepad.push()
                    return true
                }
            }
        }
        return super.onGenericMotionEvent(event)
    }

    /**
     * A physical controller, in the game's own numbering.
     *
     * Android reports it as ordinary key events, so this is a table from keycode
     * to SDL_GameControllerButton, plus the axes. When a pad is connected the runtime
     * prefers it over the overlay (input.c), which is what a player expects.
     */
    private inner class GamepadInput {
        var buttons = 0
        private val axes = IntArray(6)      // lx, ly, rx, ry, lt, rt in thousandths
        private var connected = false
        private var hats = 0

        fun keyDown(code: Int): Boolean {
            val bit = bitOf(code) ?: return false
            connected = true
            buttons = buttons or bit
            return true
        }

        fun keyUp(code: Int): Boolean {
            val bit = bitOf(code) ?: return false
            buttons = buttons and bit.inv()
            return true
        }

        private fun bitOf(code: Int): Int? {
            val button = when (code) {
                KeyEvent.KEYCODE_BUTTON_A -> PadButton.A
                KeyEvent.KEYCODE_BUTTON_B -> PadButton.B
                KeyEvent.KEYCODE_BUTTON_X -> PadButton.X
                KeyEvent.KEYCODE_BUTTON_Y -> PadButton.Y
                KeyEvent.KEYCODE_BUTTON_L1 -> PadButton.LEFT_SHOULDER
                KeyEvent.KEYCODE_BUTTON_R1 -> PadButton.RIGHT_SHOULDER
                KeyEvent.KEYCODE_BUTTON_L2 -> PadButton.LEFT_SHOULDER
                KeyEvent.KEYCODE_BUTTON_R2 -> PadButton.RIGHT_SHOULDER
                KeyEvent.KEYCODE_BUTTON_THUMBL -> PadButton.LEFT_STICK
                KeyEvent.KEYCODE_BUTTON_THUMBR -> PadButton.RIGHT_STICK
                KeyEvent.KEYCODE_BUTTON_START -> PadButton.START
                KeyEvent.KEYCODE_BUTTON_SELECT -> PadButton.BACK
                KeyEvent.KEYCODE_BUTTON_MODE -> PadButton.GUIDE
                KeyEvent.KEYCODE_DPAD_UP -> PadButton.DPAD_UP
                KeyEvent.KEYCODE_DPAD_DOWN -> PadButton.DPAD_DOWN
                KeyEvent.KEYCODE_DPAD_LEFT -> PadButton.DPAD_LEFT
                KeyEvent.KEYCODE_DPAD_RIGHT -> PadButton.DPAD_RIGHT
                else -> return null
            }
            return 1 shl button
        }

        /** Axes and hats; true if anything changed, so that a JNI call is not wasted. */
        fun motion(event: MotionEvent): Boolean {
            connected = true
            val before = axes.copyOf() + hats
            axes[0] = value(event, MotionEvent.AXIS_X)
            axes[1] = value(event, MotionEvent.AXIS_Y)
            axes[2] = value(event, MotionEvent.AXIS_Z)
            axes[3] = value(event, MotionEvent.AXIS_RZ)
            axes[4] = value(event, MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_BRAKE)
            axes[5] = value(event, MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_GAS)
            val hatX = value(event, MotionEvent.AXIS_HAT_X)
            val hatY = value(event, MotionEvent.AXIS_HAT_Y)
            // the hat is a pair of axes on Android and four buttons in the game
            var d = 0
            if (hatY < -300) d = d or (1 shl PadButton.DPAD_UP)
            if (hatY > 300) d = d or (1 shl PadButton.DPAD_DOWN)
            if (hatX < -300) d = d or (1 shl PadButton.DPAD_LEFT)
            if (hatX > 300) d = d or (1 shl PadButton.DPAD_RIGHT)
            hats = d
            return !before.contentEquals(axes + hats)
        }

        private fun value(event: MotionEvent, vararg axes: Int): Int {
            for (a in axes) {
                val v = event.getAxisValue(a)
                if (v == 0f) continue
                val thousandths = (v * 1000).toInt()
                // sticks swing both ways; triggers rest at -1 on some pads and at 0
                // on others, so for those only the far end matters
                return if (a == MotionEvent.AXIS_X || a == MotionEvent.AXIS_Y ||
                    a == MotionEvent.AXIS_Z || a == MotionEvent.AXIS_RZ
                ) thousandths.coerceIn(-1000, 1000) else thousandths.coerceIn(0, 1000)
            }
            return 0
        }

        fun push() {
            NativeGame.setPhysicalPad(connected, buttons or hats, axes[0], axes[1], axes[2], axes[3], axes[4], axes[5])
        }

        fun release() {
            buttons = 0
            hats = 0
            java.util.Arrays.fill(axes, 0)
            if (connected) push()
        }
    }
}
