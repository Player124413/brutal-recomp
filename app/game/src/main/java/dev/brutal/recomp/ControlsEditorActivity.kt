package dev.brutal.recomp

import android.app.Activity
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView

/**
 * The touch pad, in editing mode.
 *
 * The same view the game uses, with a grid: a control is dragged with a finger, and
 * the two buttons change the size of the one that was touched last. "Reset" brings
 * the default layout back, which is the one that works on a phone in landscape.
 *
 * The layout is a list of fractions of the screen, so it survives a rotation, a
 * different phone, and a tablet — nothing is tied to pixels.
 */
class ControlsEditorActivity : Activity() {

    private lateinit var overlay: TouchControlsView
    private lateinit var label: TextView
    private lateinit var paths: GamePaths
    private var original: ControlLayout? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        paths = GamePaths(this)

        overlay = TouchControlsView(this)
        overlay.layout = ControlLayout.load(paths.controls)
        overlay.editing = true

        original = overlay.layout.copy()

        label = TextView(this).apply {
            setTextColor(0xFFEDE6DE.toInt())
            textSize = 15f
            gravity = Gravity.CENTER
            text = getString(R.string.edit_hint)
        }

        val bar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER
            setBackgroundColor(0xCC120E0C.toInt())
            setPadding(16, 10, 16, 10)
        }
        fun button(res: Int, action: () -> Unit) {
            val b = Button(this)
            b.text = getString(res)
            b.setOnClickListener { action() }
            bar.addView(b, LinearLayout.LayoutParams(-2, -2).apply { marginEnd = 12 })
        }
        button(R.string.smaller) { overlay.scaleSelected(0.88f); updateLabel() }
        button(R.string.bigger) { overlay.scaleSelected(1.14f); updateLabel() }
        button(R.string.reset) {
            overlay.layout = ControlLayout()
            overlay.selected = -1
                    updateLabel()
        }
        button(R.string.cancel) {
            original?.let { overlay.layout = it }
            finish()
        }
        button(R.string.save) {
            overlay.layout.save(paths.controls)
            finish()
        }

        val root = FrameLayout(this)
        root.addView(overlay, FrameLayout.LayoutParams(-1, -1))
        root.addView(label, FrameLayout.LayoutParams(-2, -2).apply { gravity = Gravity.TOP or Gravity.CENTER_HORIZONTAL; topMargin = 16 })
        root.addView(bar, FrameLayout.LayoutParams(-1, -2).apply { gravity = Gravity.BOTTOM })
        setContentView(root)

        window.decorView.systemUiVisibility =
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
    }

    private fun updateLabel() {
        val what = overlay.selectedLabel()
        label.text = if (what.isEmpty()) getString(R.string.edit_hint) else what
    }
}
