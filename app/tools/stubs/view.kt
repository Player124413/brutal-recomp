package android.view
open class View(val context: android.content.Context) {
    var visibility = VISIBLE
    var isClickable = false
    var isFocusable = false
    var isFocusableInTouchMode = false
    var systemUiVisibility = 0
    fun setBackgroundColor(color: Int) {}
    fun setPadding(l: Int, t: Int, r: Int, b: Int) {}
    fun setOnClickListener(l: (View) -> Unit) {}
    fun requestFocus(): Boolean = true
    fun invalidate() {}
    val width: Int get() = 0
    val height: Int get() = 0
    val resources: android.content.res.Resources get() = throw Error()
    open fun onTouchEvent(event: MotionEvent): Boolean = false
    open fun onDraw(canvas: android.graphics.Canvas) {}
    open fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {}
    fun setId(id: Int) {}
    companion object {
        const val VISIBLE = 0
        const val GONE = 8
        const val SYSTEM_UI_FLAG_IMMERSIVE_STICKY = 4096
        const val SYSTEM_UI_FLAG_FULLSCREEN = 4
        const val SYSTEM_UI_FLAG_HIDE_NAVIGATION = 2
        const val SYSTEM_UI_FLAG_LAYOUT_STABLE = 256
        const val SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN = 1024
        const val SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION = 512
    }
}

class MotionEvent {
    var actionMasked = 0
    var actionIndex = 0
    var action = 0
    var pointerCount = 0
    var source = 0
    fun getPointerId(i: Int): Int = 0
    fun getX(i: Int): Float = 0f
    fun getY(i: Int): Float = 0f
    fun getAxisValue(axis: Int): Float = 0f
    companion object {
        const val ACTION_DOWN = 0
        const val ACTION_UP = 1
        const val ACTION_MOVE = 2
        const val ACTION_CANCEL = 3
        const val ACTION_POINTER_DOWN = 5
        const val ACTION_POINTER_UP = 6
        const val AXIS_X = 0
        const val AXIS_Y = 1
        const val AXIS_Z = 11
        const val AXIS_RZ = 14
        const val AXIS_LTRIGGER = 17
        const val AXIS_RTRIGGER = 18
        const val AXIS_BRAKE = 23
        const val AXIS_GAS = 22
        const val AXIS_HAT_X = 15
        const val AXIS_HAT_Y = 16
    }
}

class KeyEvent {
    companion object {
        const val KEYCODE_BACK = 4
        const val KEYCODE_DPAD_UP = 19
        const val KEYCODE_DPAD_DOWN = 20
        const val KEYCODE_DPAD_LEFT = 21
        const val KEYCODE_DPAD_RIGHT = 22
        const val KEYCODE_BUTTON_A = 96
        const val KEYCODE_BUTTON_B = 97
        const val KEYCODE_BUTTON_X = 99
        const val KEYCODE_BUTTON_Y = 100
        const val KEYCODE_BUTTON_L1 = 102
        const val KEYCODE_BUTTON_R1 = 103
        const val KEYCODE_BUTTON_L2 = 104
        const val KEYCODE_BUTTON_R2 = 105
        const val KEYCODE_BUTTON_THUMBL = 106
        const val KEYCODE_BUTTON_THUMBR = 107
        const val KEYCODE_BUTTON_START = 108
        const val KEYCODE_BUTTON_SELECT = 109
        const val KEYCODE_BUTTON_MODE = 110
    }
}

object Gravity {
    const val TOP = 48
    const val START = 8388611
    const val CENTER = 17
    const val CENTER_VERTICAL = 16
    const val CENTER_HORIZONTAL = 1
    const val BOTTOM = 80
}

class Surface
interface SurfaceHolder {
    val surface: Surface
    fun addCallback(callback: Callback)
    interface Callback {
        fun surfaceCreated(holder: SurfaceHolder)
        fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int)
        fun surfaceDestroyed(holder: SurfaceHolder)
    }
}

open class SurfaceView(context: android.content.Context) : View(context) {
    val holder: SurfaceHolder = throw Error()
    fun setZOrderMediaOverlay(onTop: Boolean) {}
}

class Window {
    val decorView: View = throw Error()
    fun addFlags(flags: Int) {}
    fun setSustainedPerformanceMode(on: Boolean) {}
    class LayoutParams { companion object { const val FLAG_KEEP_SCREEN_ON = 128 } }
}

class Display {
    val refreshRate: Float = 60f
    fun getRealMetrics(out: android.util.DisplayMetrics) {}
}

class WindowManager {
    val defaultDisplay: Display = Display()
    class LayoutParams { companion object { const val FLAG_KEEP_SCREEN_ON = 128 } }
}

class InputDevice {
    companion object {
        const val SOURCE_JOYSTICK = 16777232
        const val SOURCE_GAMEPAD = 1025
    }
}
