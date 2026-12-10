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
    companion object { const val MODE_PRIVATE = 0 }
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

    fun openInputStream(uri: android.net.Uri): java.io.InputStream? = null
}
