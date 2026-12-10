package dev.brutal.recomp

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import java.io.File
import java.io.FileOutputStream
import java.io.IOException

/**
 * Bringing the game's own files in, from wherever they are.
 *
 * The port contains no game data — it is the user's own copy of Brütal Legend — and it has
 * to end up in files/game, the folder Buddha.bin.x86 runs in. Copying four gigabytes over
 * USB is one way to do it; this is the other one: the system's folder picker (an SD card, a
 * USB stick, Downloads — anything the Storage Access Framework shows) and a plain recursive
 * copy into that folder, keeping the structure, with a progress count and a cancel.
 *
 * Nothing is unpacked or converted: the files are copied byte for byte, because the game
 * opens its own files as it always did. Two details make the copy survivable on a phone:
 *
 *   - a file that is already there with the same size is skipped, so an interrupted import
 *     is cheap to repeat, and
 *   - a file being written is called NAME.part until it is whole, so a half copy never
 *     looks like a finished one (the same trick the workflow uses for its download).
 *
 * Everything here runs on the thread the caller gives it: the launcher starts a Thread, the
 * callbacks come back on it, and the UI work is the launcher's business.
 */
class GameImport(private val context: Context, private val paths: GamePaths) {

    /** What the game's folder has to contain. The executable alone is enough to find it. */
    private val markers = listOf("Buddha.bin.x86", "OGL", "Data", "Linux")

    class Progress(val files: Int, val bytes: Long, val name: String)

    enum class Reason { DONE, NOT_FOUND, NO_SPACE }

    class Result(
        val reason: Reason,
        val where: String,
        val files: Int,
        val copied: Int,
        val skipped: Int,
        val failed: Int,
        val bytes: Long,
        val needBytes: Long,
        val freeBytes: Long,
        val error: String?,
        val cancelled: Boolean,
        /** What the picked folder actually holds, when the game was not found there. */
        val seen: String = "",
    )

    @Volatile private var stop = false

    fun cancel() {
        stop = true
    }

    /** One document in the tree. */
    private class Entry(val id: String, val name: String, val dir: Boolean, val size: Long)

    private class Tally {
        var files = 0
        var copied = 0
        var skipped = 0
        var failed = 0
        var bytes = 0L
        var error: String? = null
        var lastReport = 0L
        var lastFiles = 0
    }

    /**
     * Copy the game out of the picked folder into files/game.
     *
     * The picked folder may be the game's folder, its parent, or the root of a stick: the
     * game is looked for up to three levels down, which is the depth that covers the way a
     * GOG install and a "copy the folder here" habit both look.
     */
    fun run(tree: Uri, onProgress: (Progress) -> Unit): Result {
        val rootId = DocumentsContract.getTreeDocumentId(tree)
        val gameId = findGame(tree, rootId, 3)
            ?: return Result(
                Reason.NOT_FOUND, nameOf(tree, rootId), 0, 0, 0, 0, 0, 0, 0, null, false,
                seen = children(tree, rootId).take(8).joinToString(", ") { it.name },
            )

        val where = nameOf(tree, gameId)
        val needed = sizeOf(tree, gameId)
        val free = paths.root.usableSpace
        if (needed > 0 && needed > free) {
            return Result(Reason.NO_SPACE, where, 0, 0, 0, 0, 0, needed, free, null, false)
        }

        paths.ensureDirectories()
        val tally = Tally()
        copyDir(tree, gameId, paths.root, tally, onProgress)
        return Result(
            Reason.DONE, where, tally.files, tally.copied, tally.skipped, tally.failed,
            tally.bytes, needed, free, tally.error, stop,
        )
    }

    // ------------------------------------------------------------ the tree, as documents

    private fun children(tree: Uri, dirId: String): List<Entry> {
        val uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, dirId)
        val columns = arrayOf(
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE,
            DocumentsContract.Document.COLUMN_SIZE,
        )
        val out = ArrayList<Entry>()
        val cursor = context.contentResolver.query(uri, columns, null, null, null) ?: return out
        cursor.use { c ->
            while (c.moveToNext()) {
                val id = c.getString(0) ?: continue
                val name = c.getString(1) ?: continue
                val dir = c.getString(2) == DocumentsContract.Document.MIME_TYPE_DIR
                out.add(Entry(id, name, dir, if (dir) 0 else c.getLong(3)))
            }
        }
        return out
    }

    private fun nameOf(tree: Uri, docId: String): String {
        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, docId)
        val cursor = context.contentResolver.query(
            uri, arrayOf(DocumentsContract.Document.COLUMN_DISPLAY_NAME), null, null, null,
        ) ?: return docId
        cursor.use { c ->
            if (c.moveToNext()) c.getString(0)?.let { return it }
        }
        return docId
    }

    /**
     * The folder that holds the game: Buddha.bin.x86, or most of the names it comes with.
     *
     * Names are compared without case: the game ships as Buddha.bin.x86 and OGL, Linux, Data,
     * but a copy made on Windows (or by a person retyping) can arrive as buddha.bin.x86 and
     * ogl, and refusing that would be a bad reason to say "there is no game here".
     */
    private fun findGame(tree: Uri, dirId: String, depth: Int): String? {
        val kids = children(tree, dirId)
        val names = kids.map { it.name.lowercase() }
        val wanted = markers.map { it.lowercase() }
        if (names.contains(wanted[0]) || names.count { wanted.contains(it) } >= 2) return dirId
        if (depth == 0) return null
        for (k in kids) {
            if (!k.dir) continue
            findGame(tree, k.id, depth - 1)?.let { return it }
        }
        return null
    }

    private fun sizeOf(tree: Uri, dirId: String): Long {
        var total = 0L
        for (e in children(tree, dirId)) {
            if (stop) return total
            total += if (e.dir) sizeOf(tree, e.id) else e.size
        }
        return total
    }

    // ------------------------------------------------------------ the copy itself

    private fun copyDir(tree: Uri, dirId: String, dest: File, tally: Tally, report: (Progress) -> Unit) {
        for (e in children(tree, dirId)) {
            if (stop) return
            val target = File(dest, e.name)
            if (e.dir) {
                if (!target.isDirectory && !target.mkdirs() && !target.isDirectory) {
                    note(tally, "cannot make " + target.name)
                    continue
                }
                copyDir(tree, e.id, target, tally, report)
            } else {
                tally.files++
                if (e.size > 0 && target.length() == e.size) {
                    tally.skipped++
                    tally.bytes += e.size
                } else {
                    copyFile(tree, e, target, tally)
                }
                progressNow(tally, e.name, report)
            }
        }
    }

    private fun copyFile(tree: Uri, e: Entry, target: File, tally: Tally) {
        val part = File(target.parentFile, target.name + ".part")
        var done = false
        try {
            val input = context.contentResolver.openInputStream(documentUri(tree, e.id))
                ?: throw IOException("cannot open " + e.name)
            input.use { from ->
                FileOutputStream(part).use { to ->
                    val buf = ByteArray(1 shl 20)
                    while (true) {
                        if (stop) return
                        val n = from.read(buf)
                        if (n <= 0) break
                        to.write(buf, 0, n)
                        tally.bytes += n
                    }
                }
            }
            if (target.exists() && !target.delete()) throw IOException("cannot replace " + e.name)
            if (!part.renameTo(target)) {
                part.copyTo(target, overwrite = true)
                part.delete()
            }
            tally.copied++
            done = true
        } catch (t: Throwable) {
            note(tally, t.message ?: t.javaClass.simpleName)
        } finally {
            if (!done) part.delete()
        }
    }

    private fun documentUri(tree: Uri, docId: String): Uri =
        DocumentsContract.buildDocumentUriUsingTree(tree, docId)

    private fun note(tally: Tally, why: String) {
        tally.failed++
        if (tally.error == null) tally.error = why
    }

    /** Progress goes to the UI thread, so not once per file: every 200 ms or 256 files. */
    private fun progressNow(tally: Tally, name: String, report: (Progress) -> Unit) {
        val now = System.nanoTime()
        val due = now - tally.lastReport > 200_000_000L || tally.files - tally.lastFiles >= 256
        if (!due) return
        tally.lastReport = now
        tally.lastFiles = tally.files
        report(Progress(tally.files, tally.bytes, name))
    }
}
