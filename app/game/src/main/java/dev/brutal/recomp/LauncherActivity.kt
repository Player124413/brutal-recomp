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
        column.addView(switchRow(getString(R.string.gl_thread), null, settings.glThread) { settings.glThread = it })
        column.addView(switchRow(getString(R.string.vsync), null, settings.vsync) { settings.vsync = it })
        column.addView(switchRow(getString(R.string.stats), null, settings.stats) { settings.stats = it })
        column.addView(switchRow(getString(R.string.fps), null, settings.fps) { settings.fps = it })

        column.addView(section(getString(R.string.graphics_section)))
        column.addView(text(getString(R.string.graphics_hint), 13f, 0xFF9A9088.toInt()))
        graphicsRows(column)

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

    /**
     * Everything that ends up as a gl4es or GL-layer switch (Settings.switches(), and
     * from there env.c). The defaults are the ones the port was measured with; the rest
     * is there to try when a particular driver is slow or draws wrong.
     */
    private fun graphicsRows(column: LinearLayout) {
        column.addView(
            choiceRow(
                getString(R.string.translator), getString(R.string.translator_hint),
                Settings.translators.map { translatorLabel(it) },
                Settings.translators.indexOf(settings.translator),
            ) { i -> settings.translator = Settings.translators[i] },
            spaced(),
        )
        column.addView(
            choiceRow(
                getString(R.string.frame_buffer), getString(R.string.frame_buffer_hint),
                Settings.frameBuffers.map { frameBufferLabel(it) },
                Settings.frameBuffers.indexOf(settings.frameBuffer),
            ) { i -> settings.frameBuffer = Settings.frameBuffers[i] },
        )
        column.addView(
            choiceRow(
                getString(R.string.texture_size), getString(R.string.texture_size_hint),
                Settings.textureSizes.map { textureSizeLabel(it) },
                Settings.textureSizes.indexOf(settings.textureSize),
            ) { i -> settings.textureSize = Settings.textureSizes[i] },
        )
        column.addView(
            switchRow(getString(R.string.vertex_fog), getString(R.string.vertex_fog_hint), settings.vertexFog) {
                settings.vertexFog = it
            },
        )
        column.addView(
            switchRow(getString(R.string.vertex_buffers), getString(R.string.vertex_buffers_hint), settings.vertexBuffers) {
                settings.vertexBuffers = it
            },
        )
        column.addView(
            switchRow(getString(R.string.state_cache), getString(R.string.state_cache_hint), settings.stateCache) {
                settings.stateCache = it
            },
        )
        column.addView(
            switchRow(getString(R.string.gl_errors), getString(R.string.gl_errors_hint), settings.glErrors) {
                settings.glErrors = it
            },
        )
        column.addView(
            switchRow(getString(R.string.no_flush), getString(R.string.no_flush_hint), settings.noFlush) {
                settings.noFlush = it
            },
        )
    }

    private fun translatorLabel(id: String) =
        if (id == Settings.GL_BUILTIN) getString(R.string.translator_builtin) else getString(R.string.translator_gl4es)

    private fun frameBufferLabel(id: String) = when (id) {
        Settings.FB_BUFFER -> getString(R.string.frame_buffer_buffer)
        Settings.FB_FBO -> getString(R.string.frame_buffer_fbo)
        else -> getString(R.string.frame_buffer_default)
    }

    private fun textureSizeLabel(id: String) = when (id) {
        Settings.TEX_HALF -> getString(R.string.texture_size_half)
        Settings.TEX_SMALL -> getString(R.string.texture_size_small)
        else -> getString(R.string.texture_size_full)
    }

    /**
     * A label (and a one-line explanation under it) with the control on the right.
     * The explanation is what makes the graphics section usable without a manual:
     * "turn off if geometry disappears" says more than "Vertex buffers".
     */
    private fun settingRow(label: String, hint: String?, control: View): LinearLayout {
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        val texts = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        texts.addView(text(label, 16f, 0xFFEDE6DE.toInt()))
        if (!hint.isNullOrEmpty()) texts.addView(text(hint, 12f, 0xFF9A9088.toInt()))
        row.addView(texts, LinearLayout.LayoutParams(0, -2, 1f))
        row.addView(control)
        return row
    }

    private fun switchRow(
        label: String,
        hint: String?,
        checked: Boolean,
        onChange: (Boolean) -> Unit,
    ): LinearLayout {
        val toggle = Switch(this)
        toggle.isChecked = checked
        toggle.setOnCheckedChangeListener { _, value -> onChange(value) }
        return settingRow(label, hint, toggle)
    }

    private fun choiceRow(
        label: String,
        hint: String?,
        labels: List<String>,
        selected: Int,
        onChange: (Int) -> Unit,
    ): LinearLayout {
        val spinner = Spinner(this)
        spinner.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, labels)
        spinner.setSelection(selected.coerceAtLeast(0))
        spinner.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent: AdapterView<*>?, view: View?, position: Int, id: Long) {
                onChange(position)
            }

            override fun onNothingSelected(parent: AdapterView<*>?) = Unit
        }
        return settingRow(label, hint, spinner)
    }

    private fun resolutionRow(): LinearLayout = choiceRow(
        getString(R.string.resolution), null,
        Settings.resolutions.map {
            if (it == Settings.RES_AUTO) getString(R.string.resolution_auto) else it.substringAfter('x') + "p"
        },
        Settings.resolutions.indexOf(settings.resolution),
    ) { i -> settings.resolution = Settings.resolutions[i] }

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
