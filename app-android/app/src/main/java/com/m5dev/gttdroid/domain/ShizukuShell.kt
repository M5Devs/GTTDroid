/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

import java.io.IOException
import java.io.InputStream
import java.io.OutputStream

/**
 * The shell text Shizuku runs, built here so a JVM test can see every quote.
 *
 * Shizuku spawns `sh` as **uid 2000 (adb shell)**, which cannot read this app's
 * private folder (`/data/user/0/<this app>`, mode 0700, SELinux
 * `app_data_file`). A `cp <private path> <game path>` therefore fails with
 * "Permission denied" however good the Shizuku grant is, so nothing built here
 * ever names an app-private file as an *input*: payloads travel over the
 * process pipes instead — [ShellStream.pump] in, `cat` out.
 */
object ShizukuShell {
    /** Same window as gtt-core: 28 MB is streamed, never materialised. */
    const val CHUNK_BYTES = 64 * 1024

    /** POSIX single-quote escaping: `it's` -> `'it'\''s'`. */
    fun quote(value: String): String = "'" + value.replace("'", "'\\''") + "'"

    /**
     * Writes stdin to [destination] through a temporary file in the same
     * folder, so an interrupted transfer never leaves a half-written archive
     * where the game expects a station.
     */
    fun sink(destination: String): String {
        val directory = parentOf(destination)
        val temp = tempOf(destination)
        return "mkdir -p ${quote(directory)} && cat > ${quote(temp)} && " +
            "mv -f ${quote(temp)} ${quote(destination)}"
    }

    /** Emits a file on stdout; the app writes it into its own storage. */
    fun source(path: String): String = "cat ${quote(path)}"

    /** Size alone: the redirect keeps `wc` from appending the file name. */
    fun size(path: String): String = "wc -c < ${quote(path)}"

    fun isFile(path: String): String = "test -f ${quote(path)}"

    fun isDir(path: String): String = "test -d ${quote(path)}"

    /** Cleans up after a failed [sink]. */
    fun dropTemp(destination: String): String = "rm -f ${quote(tempOf(destination))}"

    fun removeFile(path: String): String = "rm -f ${quote(path)}"

    fun tempOf(path: String): String = "$path.tmp"

    /** `/a/b/c.osw` -> `/a/b`; a bare name -> `.`; `/x` -> `/`. */
    fun parentOf(path: String): String = when {
        '/' !in path -> "."
        path.substringBeforeLast('/').isEmpty() -> "/"
        else -> path.substringBeforeLast('/')
    }

    /** `wc -c` prints digits and a newline; anything else is not a size. */
    fun parseSize(stdout: String): Long? = stdout.trim().toLongOrNull()

    /**
     * Which station folder the game will read. `STREAMS` is the documented
     * case and what every mod tool creates, but an AIO 2.11.277 package
     * carries `assets/audio/streams`: when the shell reports the lower-case
     * folder, that is the one the game opens, and writing `STREAMS` next to it
     * would install a station nobody plays.
     */
    fun stationDir(canonical: String, lowerCaseExists: Boolean): String =
        if (lowerCaseExists) canonical.substringBeforeLast('/') + "/streams" else canonical
}

/** Copies bytes between two pipes in fixed windows. Never closes them. */
object ShellStream {
    /**
     * Pumps [source] into [sink] and returns the byte count. [onBytes] reports
     * the running total after each window, for progress rows.
     */
    fun pump(
        source: InputStream,
        sink: OutputStream,
        chunk: Int = ShizukuShell.CHUNK_BYTES,
        onBytes: ((Long) -> Unit)? = null,
    ): Long {
        require(chunk > 0) { "chunk must be positive" }
        val buffer = ByteArray(chunk)
        var total = 0L
        while (true) {
            val read = source.read(buffer)
            if (read < 0) break
            if (read == 0) continue
            try {
                sink.write(buffer, 0, read)
            } catch (error: IOException) {
                throw IOException("write failed after $total bytes: ${error.message}", error)
            }
            total += read
            onBytes?.invoke(total)
        }
        sink.flush()
        return total
    }
}
