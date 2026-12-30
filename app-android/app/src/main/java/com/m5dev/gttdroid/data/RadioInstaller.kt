/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.Context
import android.net.Uri
import android.os.ParcelFileDescriptor
import com.m5dev.gttdroid.domain.PackOutcome
import com.m5dev.gttdroid.native.GttNative
import com.m5dev.gttdroid.native.GttResult
import com.m5dev.gttdroid.native.ProgressListener
import com.m5dev.gttdroid.native.runGtt
import com.m5dev.gttdroid.native.withNativeOp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File

/**
 * Installs a custom station into GTA: SA.
 *
 * Slot preserving: the vanilla `<code>.osw` (from `files/audio/STREAMS` or,
 * when missing, straight out of the OBB) is rebuilt so only the large music
 * slots change and every DJ / jingle entry stays byte identical. Every write
 * streams through 64 KiB buffers and the OBB is never modified.
 */
class RadioInstaller(
    private val context: Context,
    private val prefs: Prefs,
) {
    enum class Stage { EXTRACTING, CLEANING, INSTALLING }

    /** Reasons the UI turns into a localised sentence. */
    enum class Failure { NO_ORIGINAL, WRITE_FAILED }

    class InstallException(val failure: Failure) : Exception(failure.name)

    data class InstallResult(
        val installed: Boolean,
        val replaced: Int,
        val entries: Int,
        val bytes: Long,
        val warnings: List<String>,
    )

    /** Local directory the game reads, when the OS lets us touch it. */
    fun streamsDir(): File? = STREAMS_DIRS
        .map(::File)
        .firstOrNull { it.isDirectory && it.canRead() && it.canWrite() }

    /** Where a station file can be read from, if we can see it directly. */
    fun stationFile(code: String): File? =
        streamsDir()?.let { File(it, "$code.osw") }?.takeIf { it.isFile }

    fun stationIdxFile(code: String): File? =
        streamsDir()?.let { File(it, "$code.osw.idx") }?.takeIf { it.isFile }

    private fun backupDir(code: String) = File(context.filesDir, "station_backup/$code")

    /** True only for stations this app installed (backup marker present). */
    fun isInstalled(code: String): Boolean =
        File(backupDir(code), "state.txt").isFile

    fun backupBytes(code: String): Long {
        val original = stationFile(code)?.length() ?: return 0L
        return original
    }

    private fun treeUri(): Uri? = prefs.gameFilesUri?.let { Uri.parse(it) }

    /**
     * @param tracksDir folder with the user's audio, already scanned.
     * @param obbUri user-picked OBB, used when the station file is not in
     *   STREAMS yet (Android 11+ cannot open `Android/obb` by path).
     */
    suspend fun apply(
        code: String,
        tracksDir: String,
        obbUri: Uri?,
        onStage: (Stage) -> Unit,
        onProgress: (Long, Long) -> Unit,
    ): InstallResult = withContext(Dispatchers.IO) {
        val work = File(context.cacheDir, "apply-$code-${System.nanoTime()}")
        work.mkdirs()
        try {
            onStage(Stage.EXTRACTING)
            val original = locateOriginal(code, work, obbUri)
                ?: throw InstallException(Failure.NO_ORIGINAL)
            /* The original may live in `work` already (extracted from the
             * SAF tree or the OBB), so outputs go to their own folder. */
            val outDir = File(work, "out").apply { mkdirs() }
            val outOsw = File(outDir, "$code.osw")
            val outIdx = File(outDir, "$code.osw.idx")

            onStage(Stage.CLEANING)
            val listener = ProgressListener { done, total -> onProgress(done, total) }
            val built = rebuild(original, tracksDir, outOsw, outIdx, listener)

            onStage(Stage.INSTALLING)
            val target = streamsDir()
            val written = when {
                target != null -> writeDirect(code, target, outOsw, outIdx)
                treeUri() != null -> writeTree(code, outOsw, outIdx)
                else -> false
            }
            if (!written) {
                /* Keep the archive so nothing is lost while the user grants
                 * access to the game folder. */
                val fallback = File(
                    context.getExternalFilesDir(null) ?: context.filesDir,
                    "GTTDroid/out",
                )
                fallback.mkdirs()
                outOsw.copyTo(File(fallback, "$code.osw"), overwrite = true)
                outIdx.copyTo(File(fallback, "$code.osw.idx"), overwrite = true)
                throw InstallException(Failure.WRITE_FAILED)
            }
            InstallResult(
                installed = written,
                replaced = built.replaced,
                entries = built.entries,
                bytes = built.bytes,
                warnings = built.warnings,
            )
        } finally {
            work.deleteRecursively()
        }
    }

    /** Copies the untouched originals back, or removes the files we created. */
    suspend fun restore(code: String): Boolean = withContext(Dispatchers.IO) {
        val backup = backupDir(code)
        val state = File(backup, "state.txt")
        val target = streamsDir()
        val tree = treeUri()
        val oswRel = "$STREAMS_REL/$code.osw"
        val idxRel = "$STREAMS_REL/$code.osw.idx"
        try {
            when {
                state.isFile && state.readText().startsWith("backup") -> {
                    val osw = File(backup, "$code.osw")
                    val idx = File(backup, "$code.osw.idx")
                    if (!osw.isFile) return@withContext false
                    val ok = when {
                        target != null -> {
                            osw.copyTo(File(target, "$code.osw"), overwrite = true)
                            if (idx.isFile) {
                                idx.copyTo(File(target, "$code.osw.idx"), overwrite = true)
                            }
                            true
                        }
                        tree != null -> {
                            val a = SafFiles.writeFileUnder(context, tree, oswRel, osw)
                            val b = if (idx.isFile) {
                                SafFiles.writeFileUnder(context, tree, idxRel, idx)
                            } else {
                                SafFiles.deleteUnder(context, tree, idxRel)
                            }
                            a && b
                        }
                        else -> false
                    }
                    if (ok) backup.deleteRecursively()
                    ok
                }
                else -> {
                    /* No original existed: our files are the override. */
                    val ok = when {
                        target != null -> {
                            File(target, "$code.osw").delete()
                            File(target, "$code.osw.idx").delete()
                            true
                        }
                        tree != null -> {
                            SafFiles.deleteUnder(context, tree, oswRel) &&
                                SafFiles.deleteUnder(context, tree, idxRel)
                        }
                        else -> false
                    }
                    if (ok) backup.deleteRecursively()
                    ok
                }
            }
        } catch (error: Throwable) {
            ErrorCenter.report("Radio restore", error)
            false
        }
    }

    private class BuildFailure(message: String) : RuntimeException(message)

    private data class BuildOutcome(
        val replaced: Int,
        val entries: Int,
        val bytes: Long,
        val warnings: List<String>,
    )

    private suspend fun rebuild(
        original: Original,
        tracksDir: String,
        outOsw: File,
        outIdx: File,
        listener: ProgressListener,
    ): BuildOutcome = withContext(Dispatchers.IO) {
        val result = runGtt {
            withNativeOp { op ->
                ParcelFileDescriptor.open(
                    original.osw,
                    ParcelFileDescriptor.MODE_READ_ONLY,
                ).use { src ->
                    val srcIdx = original.idx?.let {
                        ParcelFileDescriptor.open(it, ParcelFileDescriptor.MODE_READ_ONLY)
                    }
                    try {
                        openOutput(outOsw).use { oswPfd ->
                            openOutput(outIdx).use { idxPfd ->
                                GttNative.oswRebuild(
                                    src.fd,
                                    srcIdx?.fd ?: -1,
                                    tracksDir,
                                    oswPfd.fd,
                                    idxPfd.fd,
                                    REPLACE_MIN_BYTES,
                                    true,
                                    op,
                                    listener,
                                )
                            }
                        }
                    } finally {
                        srcIdx?.close()
                    }
                }
            }
        }
        when (result) {
            is GttResult.Err ->
                throw BuildFailure("${result.error.name}: ${result.error.message}")
            is GttResult.Ok -> {
                val outcome = RebuildOutcome.parse(result.value)
                BuildOutcome(
                    replaced = outcome.replaced,
                    entries = outcome.entries,
                    bytes = outcome.bytes,
                    warnings = outcome.warnings,
                )
            }
        }
    }

    private fun openOutput(file: File): ParcelFileDescriptor =
        ParcelFileDescriptor.open(
            file,
            ParcelFileDescriptor.MODE_CREATE or
                ParcelFileDescriptor.MODE_READ_WRITE or
                ParcelFileDescriptor.MODE_TRUNCATE,
        )

    private data class Original(val osw: File, val idx: File?)

    /** STREAMS first, the OBB second; never the other way round. */
    private suspend fun locateOriginal(code: String, work: File, obbUri: Uri?): Original? {
        val dir = streamsDir()
        if (dir != null) {
            val osw = File(dir, "$code.osw")
            if (osw.isFile) {
                val idx = File(dir, "$code.osw.idx").takeIf { it.isFile }
                return Original(osw, idx)
            }
        } else {
            val tree = treeUri()
            if (tree != null) {
                val osw = File(work, "$code.osw")
                if (SafFiles.copyUnderToFile(context, tree, "$STREAMS_REL/$code.osw", osw)) {
                    val idx = File(work, "$code.osw.idx")
                    val hasIdx = SafFiles.copyUnderToFile(
                        context,
                        tree,
                        "$STREAMS_REL/$code.osw.idx",
                        idx,
                    )
                    return Original(osw, if (hasIdx) idx else null)
                }
            }
        }
        return extractFromObb(code, work, obbUri)
    }

    private fun obbDescriptor(uri: Uri?): ParcelFileDescriptor? {
        if (uri != null) {
            runCatching { context.contentResolver.openFileDescriptor(uri, "r") }
                .getOrNull()
                ?.let { return it }
        }
        val direct = GamePaths.detect().obbFiles.firstOrNull()
            ?: return null
        return runCatching {
            ParcelFileDescriptor.open(File(direct), ParcelFileDescriptor.MODE_READ_ONLY)
        }.getOrNull()
    }

    private suspend fun extractFromObb(code: String, work: File, obbUri: Uri?): Original? {
        val descriptor = obbDescriptor(obbUri) ?: return null
        return try {
            val names = withNativeOp { op ->
                GttNative.zipList(descriptor.fd, op).map { it[0] }
            }
            val wanted = names.firstOrNull { it.substringAfterLast('/') == "$code.osw" }
                ?: return null
            val output = File(work, "$code.osw")
            val extracted = withNativeOp { op ->
                openOutput(output).use { pfd ->
                    GttNative.zipExtract(descriptor.fd, wanted, pfd.fd, op, null)
                }
            }
            if (extracted > 0) Original(output, null) else null
        } catch (error: Throwable) {
            ErrorCenter.log("Radio install", "OBB extract failed: ${ErrorCenter.describe(error)}")
            null
        } finally {
            descriptor.close()
        }
    }

    /** Backs up whatever was there, then writes both files in place. */
    private fun writeDirect(code: String, dir: File, osw: File, idx: File): Boolean {
        val backup = backupDir(code)
        backup.mkdirs()
        val existingOsw = File(dir, "$code.osw")
        val existingIdx = File(dir, "$code.osw.idx")
        val hadOriginal = existingOsw.isFile
        if (hadOriginal) {
            existingOsw.copyTo(File(backup, "$code.osw"), overwrite = true)
        }
        if (existingIdx.isFile) {
            existingIdx.copyTo(File(backup, "$code.osw.idx"), overwrite = true)
        }
        File(backup, "state.txt").writeText(if (hadOriginal) "backup" else "created")
        return try {
            osw.copyTo(existingOsw, overwrite = true)
            idx.copyTo(existingIdx, overwrite = true)
            true
        } catch (error: Throwable) {
            ErrorCenter.report("Radio install", error)
            false
        }
    }

    private fun writeTree(code: String, osw: File, idx: File): Boolean {
        val tree = treeUri() ?: return false
        val backup = backupDir(code)
        backup.mkdirs()
        val oswRel = "$STREAMS_REL/$code.osw"
        val idxRel = "$STREAMS_REL/$code.osw.idx"
        val hadOriginal = SafFiles.copyUnderToFile(context, tree, oswRel, File(backup, "$code.osw"))
        SafFiles.copyUnderToFile(context, tree, idxRel, File(backup, "$code.osw.idx"))
        File(backup, "state.txt").writeText(if (hadOriginal) "backup" else "created")
        val a = SafFiles.writeFileUnder(context, tree, oswRel, osw)
        val b = SafFiles.writeFileUnder(context, tree, idxRel, idx)
        return a && b
    }

    private companion object {
        const val REPLACE_MIN_BYTES = 800L * 1024L
        const val STREAMS_REL = "audio/STREAMS"
        val STREAMS_DIRS = listOf(
            "/storage/emulated/0/Android/data/${GamePaths.PACKAGE}/files/audio/STREAMS",
            "/sdcard/Android/data/${GamePaths.PACKAGE}/files/audio/STREAMS",
        )
    }
}

/** Lines returned by oswRebuild: replaced=, entries=, bytes=, warning=... */
data class RebuildOutcome(
    val replaced: Int,
    val entries: Int,
    val bytes: Long,
    val warnings: List<String>,
) {
    companion object {
        fun parse(lines: Array<String>): RebuildOutcome {
            var replaced = 0
            var entries = 0
            var bytes = 0L
            val warnings = mutableListOf<String>()
            for (line in lines) {
                when {
                    line.startsWith("replaced=") ->
                        replaced = line.removePrefix("replaced=").toIntOrNull() ?: 0
                    line.startsWith("entries=") ->
                        entries = line.removePrefix("entries=").toIntOrNull() ?: 0
                    line.startsWith("bytes=") ->
                        bytes = line.removePrefix("bytes=").toLongOrNull() ?: 0L
                    line.startsWith("warning=") -> warnings += line.removePrefix("warning=")
                }
            }
            return RebuildOutcome(replaced, entries, bytes, warnings)
        }
    }
}
