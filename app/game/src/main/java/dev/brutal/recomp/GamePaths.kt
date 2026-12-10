package dev.brutal.recomp

import android.content.Context
import java.io.File

/**
 * Where the game lives on the phone.
 *
 * The data comes from the user's own GOG copy: the port does not contain it (see
 * the README of the recompilation). It is copied into the app's external files
 * directory, which needs no permission and can be reached over USB:
 *
 *   Android/data/dev.brutal.recomp/files/game/Buddha.bin.x86
 *   Android/data/dev.brutal.recomp/files/game/OGL/...
 *
 * The four gigabytes of audio and cutscenes stay where they are: nothing is
 * unpacked or converted, the game reads its own files as it always did.
 */
class GamePaths(context: Context) {

    /** files/game: the folder Buddha.bin.x86 runs in (it is the working directory). */
    val root: File = File(context.getExternalFilesDir(null) ?: context.filesDir, "game")

    val executable: File get() = File(root, "Buddha.bin.x86")

    /** stdout and stderr of the game, for the launcher's log view. */
    val log: File = File(context.filesDir, "log.txt")

    /** Compiled shaders and programs, kept between runs (gl/compat.c). */
    val cache: File = File(context.filesDir, "shadercache")

    /** The touch controls the user made (see TouchControlsView). */
    val controls: File = File(context.filesDir, "controls.json")

    fun ensureDirectories() {
        root.mkdirs()
        cache.mkdirs()
    }

    /** Everything the game needs before it will start. */
    fun missing(): List<String> {
        val needed = listOf(
            "Buddha.bin.x86",
            "OGL",
            "Data",
            "Linux",
        )
        return needed.filter { !File(root, it).exists() }
    }

    fun isReady(): Boolean = missing().isEmpty()

    /** The files the game reads, for the launcher: how big the copy is. */
    fun dataSizeMb(): Long {
        var total = 0L
        val queue = ArrayDeque<File>()
        queue.add(root)
        while (queue.isNotEmpty()) {
            val f = queue.removeFirst()
            val children = f.listFiles() ?: continue
            for (c in children) {
                if (c.isDirectory) queue.add(c) else total += c.length()
            }
        }
        return total / (1024 * 1024)
    }

    fun logTail(lines: Int): String {
        if (!log.exists()) return ""
        return try {
            val all = log.readLines()
            all.takeLast(lines).joinToString("\n")
        } catch (e: Throwable) {
            ""
        }
    }
}
