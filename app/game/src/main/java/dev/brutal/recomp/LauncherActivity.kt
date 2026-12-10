package dev.brutal.recomp

import android.app.Activity
import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Intent
import android.graphics.Typeface
import android.net.Uri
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
import android.widget.Toast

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
    private lateinit var importButton: Button
    private lateinit var importStatus: TextView

    /** The running import, if there is one; null when the button means "import". */
    private var importer: GameImport? = null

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

        importButton = Button(this)
        importButton.text = getString(R.string.import_data)
        importButton.setOnClickListener { onImportClicked() }
        column.addView(importButton, spaced())

        importStatus = text("", 14f, 0xFF9A9088.toInt())
        column.addView(importStatus, spaced())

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
        val saveLog = Button(this)
        saveLog.text = getString(R.string.save_full_log)
        saveLog.setOnClickListener { chooseLogDestination() }
        column.addView(saveLog, spaced())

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

    /** Preview/copy the last 400 lines; export below streams the complete private log. */
    private fun showLog() {
        val tail = paths.logTail(LOG_LINES).ifEmpty { "—" }
        val dialog = AlertDialog.Builder(this)
        dialog.setTitle(R.string.show_log)
        val view = TextView(this)
        view.text = tail
        view.textSize = 11f
        view.setPadding(dp(16), dp(16), dp(16), dp(16))
        view.movementMethod = ScrollingMovementMethod()
        dialog.setView(view)
        dialog.setNeutralButton(R.string.copy_log) { _, _ -> copyLog(tail) }
        dialog.setNegativeButton(R.string.save_full_log) { _, _ -> chooseLogDestination() }
        dialog.setPositiveButton(android.R.string.ok, null)
        dialog.show()
    }

    private fun copyLog(text: String) {
        val clipboard = getSystemService(CLIPBOARD_SERVICE) as ClipboardManager
        clipboard.setPrimaryClip(ClipData.newPlainText(getString(R.string.show_log), text))
        Toast.makeText(this, R.string.log_copied, Toast.LENGTH_SHORT).show()
    }

    private fun chooseLogDestination() {
        if (!paths.log.isFile) {
            Toast.makeText(this, R.string.log_missing, Toast.LENGTH_LONG).show()
            return
        }
        try {
            val intent = Intent(Intent.ACTION_CREATE_DOCUMENT)
            intent.addCategory(Intent.CATEGORY_OPENABLE)
            intent.type = "text/plain"
            intent.putExtra(Intent.EXTRA_TITLE, "brutal-log.txt")
            startActivityForResult(intent, REQUEST_SAVE_LOG)
        } catch (e: Exception) {
            Toast.makeText(this, getString(R.string.log_save_failed, e.message ?: ""), Toast.LENGTH_LONG).show()
        }
    }

    private fun saveFullLog(destination: Uri) {
        Thread {
            val message = try {
                paths.log.inputStream().use { input ->
                    val output = contentResolver.openOutputStream(destination, "wt")
                        ?: throw java.io.IOException("No output stream")
                    output.use { input.copyTo(it) }
                }
                getString(R.string.log_saved)
            } catch (e: Exception) {
                getString(R.string.log_save_failed, e.message ?: "")
            }
            runOnUiThread { Toast.makeText(this, message, Toast.LENGTH_LONG).show() }
        }.start()
    }

    // ------------------------------------------------------------ importing the game

    /**
     * The system's folder picker, then a plain copy into files/game (GameImport): the data
     * is four gigabytes and belongs on an SD card or a stick, not in an APK, so the app
     * takes it from wherever the phone can read it.
     */
    private fun onImportClicked() {
        val running = importer
        if (running != null) {
            running.cancel()
            importStatus.text = getString(R.string.import_stopping)
            return
        }
        startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), REQUEST_IMPORT)
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == REQUEST_SAVE_LOG) {
            if (resultCode == RESULT_OK) data?.data?.let { saveFullLog(it) }
            return
        }
        if (requestCode != REQUEST_IMPORT || resultCode != RESULT_OK) return
        val tree: Uri = data?.data ?: return
        startImport(tree)
    }

    private fun startImport(tree: Uri) {
        val job = GameImport(this, paths)
        importer = job
        importButton.text = getString(R.string.import_cancel)
        importStatus.text = getString(R.string.import_looking)
        Thread {
            val result = job.run(tree) { p ->
                runOnUiThread {
                    if (importer === job) {
                        importStatus.text = getString(R.string.import_running, p.files, mb(p.bytes), p.name)
                    }
                }
            }
            runOnUiThread {
                if (importer !== job) return@runOnUiThread
                importer = null
                importButton.text = getString(R.string.import_data)
                importStatus.text = describe(result)
                refresh()
            }
        }.start()
    }

    private fun describe(r: GameImport.Result): String {
        val head = when (r.reason) {
            GameImport.Reason.NOT_FOUND ->
                if (r.seen.isEmpty()) getString(R.string.import_no_game)
                else getString(R.string.import_no_game_seen, r.seen)
            GameImport.Reason.NO_SPACE -> getString(R.string.import_no_space, mb(r.needBytes), mb(r.freeBytes))
            GameImport.Reason.DONE ->
                if (r.cancelled) getString(R.string.import_stopped, r.copied, mb(r.bytes))
                else getString(R.string.import_done, r.copied, mb(r.bytes))
        }
        val parts = ArrayList<String>()
        parts.add(head)
        if (r.skipped > 0) parts.add(getString(R.string.import_skipped, r.skipped))
        if (r.failed > 0) parts.add(getString(R.string.import_failed, r.failed, r.error ?: "?"))
        if (r.where.isNotEmpty() && r.reason != GameImport.Reason.NOT_FOUND) {
            parts.add(getString(R.string.import_from, r.where))
        }
        return parts.joinToString("  ·  ")
    }

    /** Bytes as something a person reads: MB below a gigabyte, GB above. */
    private fun mb(bytes: Long): String {
        if (bytes >= 1_000_000_000L) return String.format("%.2f GB", bytes / 1e9)
        return String.format("%d MB", bytes / (1024 * 1024))
    }

    override fun onDestroy() {
        importer?.cancel()
        importer = null
        super.onDestroy()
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
        column.addView(
            switchRow(getString(R.string.dump_shaders), getString(R.string.dump_shaders_hint), settings.dumpShaders) {
                settings.dumpShaders = it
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

    private companion object {
        const val REQUEST_IMPORT = 41
        const val REQUEST_SAVE_LOG = 42

        /** How much of the log the dialog shows, and copies: the end is where the reason is. */
        const val LOG_LINES = 400
    }
}
