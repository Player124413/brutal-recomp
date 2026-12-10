package dev.brutal.recomp

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.graphics.Typeface
import android.os.Bundle
import android.text.method.ScrollingMovementMethod
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.AdapterView
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.Switch
import android.widget.TextView

/**
 * The launcher: whether the game data is there, what the phone is, and the handful
 * of settings that decide how the game runs.
 *
 * It is deliberately plain: no libraries, no themes beyond one style, no animation.
 * Everything it does is a SharedPreferences write, and the game reads those once at
 * the start (jni.c, platform.c); nothing here is in the game's way once it runs.
 */
class LauncherActivity : Activity() {

    private lateinit var paths: GamePaths
    private lateinit var settings: Settings

    private lateinit var status: TextView
    private lateinit var help: TextView
    private lateinit var play: Button
    private lateinit var device: TextView

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        paths = GamePaths(this)
        settings = Settings(this)
        paths.ensureDirectories()

        val column = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(28), dp(28), dp(28), dp(28))
        }

        column.addView(title(getString(R.string.launcher_title), 34f))
        column.addView(text(getString(R.string.launcher_subtitle), 15f, 0xFF9A9088.toInt()))

        device = text("", 14f, 0xFF9A9088.toInt())
        column.addView(device, spaced())

        column.addView(section(getString(R.string.data_section)))

        status = text("", 16f, 0xFFEDE6DE.toInt())
        column.addView(status, spaced())

        help = text("", 14f, 0xFF9A9088.toInt())
        help.movementMethod = ScrollingMovementMethod()
        column.addView(help, spaced())

        val recheck = Button(this)
        recheck.text = getString(R.string.recheck)
        recheck.setOnClickListener { refresh() }
        column.addView(recheck, spaced())

        play = Button(this)
        play.text = getString(R.string.play)
        play.textSize = 20f
        play.setOnClickListener { startGame() }
        column.addView(play, LinearLayout.LayoutParams(-1, dp(64)).apply { topMargin = dp(20) })

        val controls = Button(this)
        controls.text = getString(R.string.controls)
        controls.setOnClickListener {
            startActivity(Intent(this, ControlsEditorActivity::class.java))
        }
        column.addView(controls, spaced())

        column.addView(section(getString(R.string.settings)))
        column.addView(resolutionRow(), spaced())
        column.addView(switchRow(getString(R.string.gl_thread), settings.glThread) { settings.glThread = it })
        column.addView(switchRow(getString(R.string.vsync), settings.vsync) { settings.vsync = it })
        column.addView(switchRow(getString(R.string.stats), settings.stats) { settings.stats = it })
        column.addView(switchRow(getString(R.string.fps), settings.fps) { settings.fps = it })

        val log = Button(this)
        log.text = getString(R.string.show_log)
        log.setOnClickListener { showLog() }
        column.addView(log, spaced())

        val scroller = ScrollView(this)
        scroller.addView(column)
        setContentView(scroller)

        refresh()
    }

    override fun onResume() {
        super.onResume()
        refresh()
    }

    // ------------------------------------------------------------ the state of things

    private fun refresh() {
        val deviceInfo = try {
            NativeGame.device()
        } catch (e: Throwable) {
            NativeGame.Device(getString(R.string.device_unknown), 0, 0, 0, 0)
        }
        val ghz = deviceInfo.maxGhz / 1000.0
        val tier = when (deviceInfo.tier) {
            2 -> "high"
            1 -> "mid"
            else -> "low"
        }
        device.text = getString(
            R.string.device_line,
            deviceInfo.name, deviceInfo.cores, ghz, deviceInfo.memoryMb, tier,
        )

        val missing = paths.missing()
        if (missing.isEmpty()) {
            status.text = getString(R.string.data_ready) + "  (" + paths.dataSizeMb() + " MB)"
            status.setTextColor(0xFF7CC44B.toInt())
            help.text = paths.root.absolutePath
            help.visibility = View.VISIBLE
            play.isEnabled = true
        } else {
            status.text = getString(R.string.data_missing) + ": " + missing.joinToString(", ")
            status.setTextColor(0xFFC4423B.toInt())
            help.text = getString(R.string.data_help, paths.root.absolutePath)
            help.visibility = View.VISIBLE
            play.isEnabled = false
        }
    }

    private fun startGame() {
        if (!paths.isReady()) {
            refresh()
            return
        }
        startActivity(Intent(this, GameActivity::class.java))
    }

    private fun showLog() {
        val tail = paths.logTail(400)
        val dialog = AlertDialog.Builder(this)
        dialog.setTitle(R.string.show_log)
        val view = TextView(this)
        view.text = tail.ifEmpty { "—" }
        view.textSize = 11f
        view.setPadding(dp(16), dp(16), dp(16), dp(16))
        view.movementMethod = ScrollingMovementMethod()
        dialog.setView(view)
        dialog.setPositiveButton(android.R.string.ok, null)
        dialog.show()
    }

    // ------------------------------------------------------------ the widgets

    private fun resolutionRow(): LinearLayout {
        val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        row.addView(text(getString(R.string.resolution), 16f, 0xFFEDE6DE.toInt()), LinearLayout.LayoutParams(0, -2, 1f))
        val spinner = Spinner(this)
        val labels = Settings.resolutions.map {
            if (it == Settings.RES_AUTO) getString(R.string.resolution_auto) else it.substringAfter('x') + "p"
        }
        spinner.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, labels)
        spinner.setSelection(Settings.resolutions.indexOf(settings.resolution).coerceAtLeast(0))
        spinner.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent: AdapterView<*>?, view: View?, position: Int, id: Long) {
                settings.resolution = Settings.resolutions[position]
            }

            override fun onNothingSelected(parent: AdapterView<*>?) = Unit
        }
        row.addView(spinner)
        return row
    }

    private fun switchRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit): LinearLayout {
        val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL }
        row.addView(text(label, 16f, 0xFFEDE6DE.toInt()), LinearLayout.LayoutParams(0, -2, 1f))
        val toggle = Switch(this)
        toggle.isChecked = checked
        toggle.setOnCheckedChangeListener { _, value -> onChange(value) }
        row.addView(toggle)
        return row
    }

    private fun title(text: String, size: Float) = TextView(this).apply {
        this.text = text
        textSize = size
        setTextColor(0xFFE4581F.toInt())
        typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
    }

    private fun text(value: String, size: Float, color: Int) = TextView(this).apply {
        text = value
        textSize = size
        setTextColor(color)
    }

    private fun section(value: String) = TextView(this).apply {
        text = value.uppercase()
        textSize = 12f
        letterSpacing = 0.16f
        setTextColor(0xFF9A9088.toInt())
        setPadding(0, dp(28), 0, dp(8))
    }

    private fun spaced() = LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(10) }

    private fun dp(value: Int): Int =
        TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value.toFloat(), resources.displayMetrics).toInt()
}
