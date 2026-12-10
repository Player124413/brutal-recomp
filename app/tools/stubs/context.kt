package android.content
import java.io.File
open class Context {
    fun getSharedPreferences(file: String, mode: Int): SharedPreferences = throw Error()
    val filesDir: File get() = throw Error()
    val externalFilesDir: File? get() = null
    fun getExternalFilesDir(type: String?): File? = null
    fun getString(id: Int): String = throw Error()
    fun getString(id: Int, vararg args: Any?): String = throw Error()
    val resources: android.content.res.Resources get() = throw Error()
    val contentResolver: ContentResolver get() = ContentResolver()
    fun getSystemService(name: String): Any? = null
    companion object {
        const val MODE_PRIVATE = 0
        const val CLIPBOARD_SERVICE = "clipboard"
    }
}

/**
 * Only the two calls the game's importer makes: a query over a document tree (the columns
 * are DocumentsContract.Document.COLUMN_*) and a stream to copy a file out of it.
 */
class ContentResolver {
    fun query(
        uri: android.net.Uri,
        projection: Array<String>?,
        selection: String?,
        selectionArgs: Array<String>?,
        sortOrder: String?,
    ): android.database.Cursor? = null

    fun openOutputStream(uri: android.net.Uri, mode: String): java.io.OutputStream? = null

    fun openInputStream(uri: android.net.Uri): java.io.InputStream? = null
}

/**
 * The dialog listeners: `fun interface`, so that the app can pass a lambda to
 * `AlertDialog.Builder.setNeutralButton(id) { _, _ -> ... }` exactly as it does on the phone.
 */
class DialogInterface {
    fun interface OnClickListener {
        fun onClick(dialog: DialogInterface?, which: Int)
    }
}

/**
 * The clipboard, as much of it as the launcher uses: one piece of text, put there by the
 * log dialog so that a log can be sent without a screenshot.
 */
class ClipData {
    companion object {
        fun newPlainText(label: CharSequence?, text: CharSequence?): ClipData = ClipData()
    }
}

class ClipboardManager {
    fun setPrimaryClip(clip: ClipData) {}
}
