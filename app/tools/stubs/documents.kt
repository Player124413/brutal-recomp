package android.provider

/**
 * The Storage Access Framework's document tree: the constants the columns come back under,
 * and the two builders that turn a document id into the content:// address of a document or
 * of its children. Signatures as in the SDK, because the names are all this app needs.
 */
object DocumentsContract {
    object Document {
        const val COLUMN_DOCUMENT_ID = "_id"
        const val COLUMN_DISPLAY_NAME = "_display_name"
        const val COLUMN_MIME_TYPE = "mime_type"
        const val COLUMN_SIZE = "_size"
        const val MIME_TYPE_DIR = "vnd.android.document/directory"
    }

    fun getTreeDocumentId(treeUri: android.net.Uri): String = ""
    fun buildChildDocumentsUriUsingTree(treeUri: android.net.Uri, parentDocumentId: String): android.net.Uri =
        android.net.Uri()

    fun buildDocumentUriUsingTree(treeUri: android.net.Uri, documentId: String): android.net.Uri =
        android.net.Uri()
}
