package dev.brutal.recomp

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.view.MotionEvent
import android.view.View
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min

/**
 * The touch pad over the game.
 *
 * The view owns the whole interaction: it hit-tests, it keeps the sticks inside
 * their ring, it applies the dead zone, and it pushes the result to the runtime with
 * one JNI call per touch event ([NativeGame.setPad]) — never once per frame, and
 * never from a second thread.
 *
 * It draws itself with a Canvas, so it costs nothing while a finger rests and one
 * redraw when a finger moves. A real controller plugged in takes over: the runtime
 * gives it priority (input.c), the overlay stays visible but its state is ignored.
 *
 * In [editing] mode nothing is sent to the game: controls are dragged, and the
 * Activity's buttons change the size of the selected one.
 */
class TouchControlsView(context: Context) : View(context) {

    var layout: ControlLayout = ControlLayout()
        set(value) {
            field = value
            invalidate()
        }

    var editing: Boolean = false
        set(value) {
            field = value
            if (value) {
                releaseAll()
            } else {
                selected = -1
                invalidate()
            }
        }

    /** Which control the editor's + and - buttons act on. */
    var selected: Int = -1

    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val stroke = Paint(Paint.ANTI_ALIAS_FLAG)
    private val text = Paint(Paint.ANTI_ALIAS_FLAG)
    private val grid = Paint(Paint.ANTI_ALIAS_FLAG)

    /** pointer id -> the control it belongs to, and what it is doing there */
    private val pointerControl = HashMap<Int, Int>()
    private val pointerOffset = HashMap<Int, FloatArray>() // for the editor: where it grabbed

    private val dpadButtons = HashMap<Int, Int>()      // per pointer: the d-pad buttons pressed
    private val leftStick = FloatArray(2)
    private val rightStick = FloatArray(2)
    private val pressed = HashSet<Int>()               // control indices held down

    init {
        fill.style = Paint.Style.FILL
        fill.color = Color.argb(90, 235, 230, 220)
        stroke.style = Paint.Style.STROKE
        stroke.color = Color.argb(170, 235, 230, 220)
        text.color = Color.argb(225, 20, 16, 14)
        text.textAlign = Paint.Align.CENTER
        text.typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
        grid.color = Color.argb(40, 255, 255, 255)
        grid.style = Paint.Style.STROKE
        grid.strokeWidth = 2f
        isClickable = true
        isFocusable = false
    }

    private fun px(fraction: Float, of: Int) = fraction * of

    private fun center(c: Control): FloatArray = floatArrayOf(px(c.x, width), px(c.y, height), px(c.radius, min(width, height)))

    // ---------------------------------------------------------------- drawing

    override fun onDraw(canvas: Canvas) {
        if (editing) {
            // a grid, so that a control can be lined up with the others
            val step = min(width, height) / 8f
            var x = step
            while (x < width) { canvas.drawLine(x, 0f, x, height.toFloat(), grid); x += step }
            var y = step
            while (y < height) { canvas.drawLine(0f, y, width.toFloat(), y, grid); y += step }
        }
        for ((index, c) in layout.controls.withIndex()) {
            val (cx, cy, r) = center(c)
            val held = pressed.contains(index)
            val chosen = editing && index == selected
            stroke.strokeWidth = if (chosen) 6f else 3f
            stroke.color = if (chosen) Color.argb(230, 228, 88, 31) else Color.argb(170, 235, 230, 220)
            when (c.type) {
                ControlType.STICK -> drawStick(canvas, c, cx, cy, r, held)
                ControlType.BUTTON -> drawButton(canvas, cx, cy, r, c.label, held)
                ControlType.TRIGGER -> drawTrigger(canvas, cx, cy, r, c.label, held)
                ControlType.DPAD -> drawDpad(canvas, cx, cy, r, held)
            }
        }
    }

    private fun drawStick(canvas: Canvas, c: Control, cx: Float, cy: Float, r: Float, held: Boolean) {
        fill.color = if (held) Color.argb(110, 235, 230, 220) else Color.argb(55, 235, 230, 220)
        canvas.drawCircle(cx, cy, r, fill)
        canvas.drawCircle(cx, cy, r, stroke)
        val v = if (c.code == 0) leftStick else rightStick
        val kx = cx + v[0] * r * 0.62f
        val ky = cy + v[1] * r * 0.62f
        fill.color = if (held) Color.argb(200, 228, 88, 31) else Color.argb(140, 235, 230, 220)
        canvas.drawCircle(kx, ky, r * 0.38f, fill)
    }

    private fun drawButton(canvas: Canvas, cx: Float, cy: Float, r: Float, label: String, held: Boolean) {
        fill.color = if (held) Color.argb(190, 228, 88, 31) else Color.argb(85, 235, 230, 220)
        canvas.drawCircle(cx, cy, r, fill)
        canvas.drawCircle(cx, cy, r, stroke)
        text.textSize = r * (if (label.length > 1) 0.72f else 0.95f)
        canvas.drawText(label, cx, cy + text.textSize * 0.36f, text)
    }

    private fun drawTrigger(canvas: Canvas, cx: Float, cy: Float, r: Float, label: String, held: Boolean) {
        val box = RectF(cx - r * 1.5f, cy - r * 0.75f, cx + r * 1.5f, cy + r * 0.75f)
        fill.color = if (held) Color.argb(190, 228, 88, 31) else Color.argb(85, 235, 230, 220)
        canvas.drawRoundRect(box, r * 0.6f, r * 0.6f, fill)
        canvas.drawRoundRect(box, r * 0.6f, r * 0.6f, stroke)
        text.textSize = r * 0.9f
        canvas.drawText(label, cx, cy + text.textSize * 0.36f, text)
    }

    private fun drawDpad(canvas: Canvas, cx: Float, cy: Float, r: Float, held: Boolean) {
        fill.color = if (held) Color.argb(150, 228, 88, 31) else Color.argb(70, 235, 230, 220)
        val arm = r * 0.42f
        val long = r
        canvas.drawRect(cx - arm, cy - long, cx + arm, cy + long, fill)
        canvas.drawRect(cx - long, cy - arm, cx + long, cy + arm, fill)
        canvas.drawCircle(cx, cy, r, stroke)
    }

    // ---------------------------------------------------------------- touch

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = event.actionIndex
                began(event.getPointerId(i), event.getX(i), event.getY(i))
            }
            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until event.pointerCount) {
                    moved(event.getPointerId(i), event.getX(i), event.getY(i))
                }
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                ended(event.getPointerId(event.actionIndex))
            }
            MotionEvent.ACTION_CANCEL -> releaseAll()
        }
        invalidate()
        return true
    }

    private fun began(id: Int, x: Float, y: Float) {
        if (editing) {
            var best = -1
            var bestDistance = Float.MAX_VALUE
            for ((index, c) in layout.controls.withIndex()) {
                val (cx, cy, r) = center(c)
                val d = hypot(x - cx, y - cy)
                if (d < max(r * 1.4f, 64f) && d < bestDistance) {
                    best = index
                    bestDistance = d
                }
            }
            if (best >= 0) {
                selected = best
                pointerControl[id] = best
                val (cx, cy, _) = center(layout.controls[best])
                pointerOffset[id] = floatArrayOf(x - cx, y - cy)
            }
            return
        }
        for ((index, c) in layout.controls.withIndex()) {
            val (cx, cy, r) = center(c)
            val d = hypot(x - cx, y - cy)
            val reach = when (c.type) {
                ControlType.STICK -> r * 1.6f
                ControlType.TRIGGER -> max(r * 1.5f, r * 0.75f)
                ControlType.BUTTON, ControlType.DPAD -> r * 1.35f
            }
            if (d > reach) continue
            if (pointerControl.containsValue(index) && c.type != ControlType.DPAD) continue
            pointerControl[id] = index
            pressed.add(index)
            if (c.type == ControlType.STICK) {
                stickMoved(c, x, y)
            } else if (c.type == ControlType.DPAD) {
                dpadMoved(id, c, x, y)
            }
            break
        }
        push()
    }

    private fun moved(id: Int, x: Float, y: Float) {
        val index = pointerControl[id] ?: return
        val c = layout.controls.getOrNull(index) ?: return
        if (editing) {
            val off = pointerOffset[id] ?: floatArrayOf(0f, 0f)
            c.x = ((x - off[0]) / width).coerceIn(0.04f, 0.96f)
            c.y = ((y - off[1]) / height).coerceIn(0.04f, 0.96f)
            return
        }
        when (c.type) {
            ControlType.STICK -> stickMoved(c, x, y)
            ControlType.DPAD -> dpadMoved(id, c, x, y)
            else -> Unit
        }
        push()
    }

    private fun ended(id: Int) {
        val index = pointerControl.remove(id) ?: return
        pointerOffset.remove(id)
        dpadButtons.remove(id)
        // a control held by another finger stays held
        if (!pointerControl.containsValue(index)) pressed.remove(index)
        val c = layout.controls.getOrNull(index) ?: return
        if (!editing) {
            when (c.type) {
                ControlType.STICK -> {
                    val stick = if (c.code == 0) leftStick else rightStick
                    stick[0] = 0f
                    stick[1] = 0f
                }
                ControlType.DPAD -> Unit
                else -> Unit
            }
            push()
        }
    }

    /** The Activity is going away from the game: no finger is still on the glass. */
    fun releaseTouches() {
        releaseAll()
        invalidate()
    }

    private fun releaseAll() {
        pointerControl.clear()
        pointerOffset.clear()
        pressed.clear()
        dpadButtons.clear()
        leftStick[0] = 0f; leftStick[1] = 0f
        rightStick[0] = 0f; rightStick[1] = 0f
        if (!editing) NativeGame.setPad(0, 0, 0, 0, 0, 0, 0)
    }

    /** The stick follows the finger, with a dead zone and a squared response. */
    private fun stickMoved(c: Control, x: Float, y: Float) {
        val (cx, cy, r) = center(c)
        var dx = (x - cx) / (r * 1.15f)
        var dy = (y - cy) / (r * 1.15f)
        val length = hypot(dx, dy)
        if (length > 1f) {
            dx /= length
            dy /= length
        }
        val dead = 0.14f
        val m = hypot(dx, dy)
        if (m < dead) {
            dx = 0f; dy = 0f
        } else {
            val scaled = (m - dead) / (1f - dead)
            val f = scaled / m
            dx *= f; dy *= f
        }
        val stick = if (c.code == 0) leftStick else rightStick
        stick[0] = dx
        stick[1] = dy
    }

    /** The d-pad: one control, four buttons, and diagonals when the finger is between. */
    private fun dpadMoved(id: Int, c: Control, x: Float, y: Float) {
        val (cx, cy, r) = center(c)
        var buttons = 0
        if (y < cy - r * 0.18f) buttons = buttons or (1 shl PadButton.DPAD_UP)
        if (y > cy + r * 0.18f) buttons = buttons or (1 shl PadButton.DPAD_DOWN)
        if (x < cx - r * 0.18f) buttons = buttons or (1 shl PadButton.DPAD_LEFT)
        if (x > cx + r * 0.18f) buttons = buttons or (1 shl PadButton.DPAD_RIGHT)
        dpadButtons[id] = buttons
    }

    private fun push() {
        var buttons = 0
        for (index in pressed) {
            val c = layout.controls.getOrNull(index) ?: continue
            when (c.type) {
                ControlType.BUTTON, ControlType.TRIGGER -> buttons = buttons or (1 shl c.code)
                ControlType.DPAD -> for (b in dpadButtons.values) buttons = buttons or b
                ControlType.STICK -> {
                    // the stick is a button when it is pushed all the way: L3/R3
                    val v = if (c.code == 0) leftStick else rightStick
                    if (hypot(v[0], v[1]) > 0.97f) {
                        buttons = buttons or (1 shl if (c.code == 0) PadButton.LEFT_STICK else PadButton.RIGHT_STICK)
                    }
                }
            }
        }
        val lx = (leftStick[0] * 1000).toInt().coerceIn(-1000, 1000)
        val ly = (leftStick[1] * 1000).toInt().coerceIn(-1000, 1000)
        val rx = (rightStick[0] * 1000).toInt().coerceIn(-1000, 1000)
        val ry = (rightStick[1] * 1000).toInt().coerceIn(-1000, 1000)
        NativeGame.setPad(buttons, lx, ly, rx, ry, 0, 0)
    }

    // ---------------------------------------------------------------- editing

    /** The Activity's + and - buttons: the selected control grows or shrinks. */
    fun scaleSelected(factor: Float) {
        val c = layout.controls.getOrNull(selected) ?: return
        c.radius = (c.radius * factor).coerceIn(0.02f, 0.2f)
        invalidate()
    }

    /** The control under the middle of the screen, if any: for the editor's label. */
    fun selectedLabel(): String {
        val c = layout.controls.getOrNull(selected) ?: return ""
        val kind = when (c.type) {
            ControlType.STICK -> if (c.code == 0) context.getString(R.string.stick_left) else context.getString(R.string.stick_right)
            ControlType.DPAD -> context.getString(R.string.dpad)
            ControlType.TRIGGER -> c.label
            ControlType.BUTTON -> c.label
        }
        return kind
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        invalidate()
    }

    /** The angle of a stick, for the log: 0 is up, clockwise. */
    fun stickAngle(left: Boolean): Int {
        val v = if (left) leftStick else rightStick
        if (abs(v[0]) < 0.01f && abs(v[1]) < 0.01f) return -1
        return (Math.toDegrees(atan2(v[0].toDouble(), -v[1].toDouble())).toInt() + 360) % 360
    }
}
