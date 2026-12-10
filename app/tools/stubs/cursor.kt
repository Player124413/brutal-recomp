package android.database

/** What a query over a document tree comes back as: rows of strings and lengths. */
interface Cursor : java.io.Closeable {
    fun moveToNext(): Boolean
    fun getString(column: Int): String?
    fun getLong(column: Int): Long
}
