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
import com.m5dev.gttdroid.domain.InstallEstimate
import com.m5dev.gttdroid.domain.ObbStationHit
import com.m5dev.gttdroid.domain.hasEnoughSpace
import com.m5dev.gttdroid.native.GttError
import com.m5dev.gttdroid.native.GttNative
import com.m5dev.gttdroid.native.GttResult
import com.m5dev.gttdroid.native.ProgressListener
import com.m5dev.gttdroid.native.runGtt
import com.m5dev.gttdroid.native.withNativeOp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.Closeable
import java.io.File
import java.io.IOException

/**
 * Installs a custom station into GTA: SA.
 *
 * Single-copy pipeline: the vanilla `<code>.osw` is read from
 * `files/audio/STREAMS`, from the granted SAF tree, or straight out of
 * `main.*.obb` through a byte-range window, and the rebuilt archive is
 * streamed once into `<code>.osw.tmp` next to the destination. Nothing goes
 * through the app cache, nothing is copied twice, and the `.tmp` files are
 * renamed into place only after the last byte was written.
 *
 * Space: slots share one payload per unique track (gtt-core dedupes), so a
 * 53 MB compilation costs ~53 MB and not ~860 MB. [estimate] reports the exact
 * size before the first byte is written; ENOSPC from the kernel becomes
 * [Failure.NO_SPACE] carrying the numbers the UI shows.
 */
class RadioInstaller(
    private val context: Context,
    private val prefs: Prefs,
) {
    enum class Stage { EXTRACTING, CLEANING, INSTALLING }

    /** Reasons the UI turns into a localised sentence. */
    enum class Failure { NO_ORIGINAL, WRITE_FAILED, NO_SPACE }

    class InstallException(
        val failure: Failure,
        val neededBytes: Long = 0,
        val freeBytes: Long = 0,
    ) : Exception(failure.name)

    data class InstallResult(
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
    fun isInstalled(code: String): Boolean = File(backupDir(code), "state.txt").isFile

    /** Bytes a backup would cost on the SAF path, where it is a copy. */
    fun backupBytes(code: String): Long {
        if (streamsDir() != null) return 0L
        val tree = treeUri() ?: return 0L
        val osw = SafFiles.findUnder(context, tree, "$STREAMS_REL/$code.osw")
            ?.let { SafFiles.size(context, it) } ?: 0L
        val idx = SafFiles.findUnder(context, tree, "$STREAMS_REL/$code.osw.idx")
            ?.let { SafFiles.size(context, it) } ?: 0L
        return osw.coerceAtLeast(0L) + idx.coerceAtLeast(0L)
    }

    private fun treeUri(): Uri? = prefs.gameFilesUri?.let { Uri.parse(it) }

    /** Exact size of the archive an install would write, or null without a source. */
    suspend fun estimate(code: String, tracksDir: String, obbUri: Uri?): InstallEstimate? =
        withContext(Dispatchers.IO) {
            val source = openSource(code, obbUri) ?: return@withContext null
            source.use { src ->
                val result = runGtt {
                    withNativeOp { op ->
                        when (src) {
                            is Source.Local -> GttNative.oswEstimate(
                                src.osw.fd,
                                src.idx?.fd ?: -1,
                                tracksDir,
                                REPLACE_MIN_BYTES,
                                op,
                            )
                            is Source.InObb -> GttNative.oswEstimateFromObb(
                                src.obb.fd,
                                src.entry,
                                tracksDir,
                                REPLACE_MIN_BYTES,
                                op,
                            )
                        }
                    }
                }
                (result as? GttResult.Ok)?.value?.let(InstallEstimate::parse)
            }
        }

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
        onStage(Stage.EXTRACTING)
        val estimate = estimate(code, tracksDir, obbUri)
            ?: throw InstallException(Failure.NO_ORIGINAL)
        /* Our own leftovers go first, so they cannot hide free space. */
        cleanStaleTemp()
        val direct = streamsDir()
        val tree = treeUri()
        if (direct == null && tree == null) throw InstallException(Failure.WRITE_FAILED)
        val free = Storage.freeBytes((direct ?: context.cacheDir).absolutePath)
        val needed = estimate.totalBytes + if (direct == null) backupBytes(code) else 0L
        if (!hasEnoughSpace(free, needed)) {
            throw InstallException(Failure.NO_SPACE, needed, free)
        }

        val listener = ProgressListener { done, total -> onProgress(done, total) }
        try {
            if (direct != null) {
                installDirect(code, direct, tracksDir, obbUri, listener, onStage)
            } else {
                installTree(code, tree!!, tracksDir, obbUri, listener, onStage)
            }
        } catch (error: InstallException) {
            throw error
        } catch (error: Throwable) {
            ErrorCenter.report("Radio install", error)
            throw InstallException(Failure.WRITE_FAILED)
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
                            val a = moveOrCopy(osw, File(target, "$code.osw"))
                            val b = !idx.isFile || moveOrCopy(idx, File(target, "$code.osw.idx"))
                            a && b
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

    /**
     * Removes GTTDroid's own scratch files (`cache/apply-*`, `*.osw.tmp` next
     * to the station, SAF `.tmp` documents). Never touches music, saves or the
     * game's OBB. Returns the number of bytes reclaimed.
     */
    fun cleanStaleTemp(): Long {
        var freed = 0L
        context.cacheDir.listFiles()?.forEach { file ->
            if (file.name.startsWith("apply-")) {
                freed += directorySize(file)
                file.deleteRecursively()
            }
        }
        streamsDir()?.listFiles()?.forEach { file ->
            if (isTempName(file.name)) {
                freed += file.length()
                file.delete()
            }
        }
        treeUri()?.let { tree ->
            SafFiles.deleteTempUnder(context, tree, STREAMS_REL, TEMP_SUFFIXES)
        }
        return freed
    }

    private class BuildFailure(message: String) : RuntimeException(message)

    private data class BuildOutcome(
        val replaced: Int,
        val entries: Int,
        val bytes: Long,
        val warnings: List<String>,
    )

    /** The station to read from: a local/SAF descriptor pair or an OBB entry. */
    private sealed class Source : Closeable {
        class Local(
            val osw: ParcelFileDescriptor,
            val idx: ParcelFileDescriptor?,
        ) : Source() {
            override fun close() {
                idx?.close()
                osw.close()
            }
        }

        class InObb(
            val obb: ParcelFileDescriptor,
            val entry: String,
        ) : Source() {
            override fun close() = obb.close()
        }
    }

    /** STREAMS first, the SAF tree second, the OBB last. */
    private suspend fun openSource(code: String, obbUri: Uri?): Source? {
        val file = stationFile(code)
        if (file != null) {
            val osw = openRead(file) ?: return null
            val idx = stationIdxFile(code)?.let { openRead(it) }
            return Source.Local(osw, idx)
        }
        val tree = treeUri()
        if (tree != null) {
            val oswUri = SafFiles.findUnder(context, tree, "$STREAMS_REL/$code.osw")
            if (oswUri != null) {
                val osw = SafFiles.openDescriptor(context, oswUri, "r") ?: return null
                val idxUri = SafFiles.findUnder(context, tree, "$STREAMS_REL/$code.osw.idx")
                val idx = idxUri?.let { SafFiles.openDescriptor(context, it, "r") }
                return Source.Local(osw, idx)
            }
        }
        return openFromObb(code, obbUri)
    }

    private fun openRead(file: File): ParcelFileDescriptor? = runCatching {
        ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY)
    }.getOrNull()

    private suspend fun openFromObb(code: String, obbUri: Uri?): Source? {
        val descriptor = obbDescriptor(obbUri) ?: return null
        val hit = findInObb(descriptor.fd, code)
        if (hit == null || !hit.found || hit.name == null) {
            descriptor.close()
            return null
        }
        return Source.InObb(descriptor, hit.name)
    }

    private suspend fun findInObb(fd: Int, code: String): ObbStationHit? {
        val result = runGtt {
            withNativeOp { op ->
                ObbStationHit.parse(GttNative.zipFindStation(fd, code, "osw", op))
            }
        }
        val hit = (result as? GttResult.Ok)?.value ?: return null
        if (!hit.found) {
            val samples = hit.samples.take(10).joinToString(", ")
            ErrorCenter.log(
                "Radio install",
                "no $code.osw in the OBB (${hit.entries} entries); .osw paths seen: $samples",
            )
        }
        return hit
    }

    private fun obbDescriptor(uri: Uri?): ParcelFileDescriptor? {
        if (uri != null) {
            runCatching { context.contentResolver.openFileDescriptor(uri, "r") }
                .getOrNull()
                ?.let { return it }
        }
        val direct = GamePaths.detect().obbFiles.firstOrNull() ?: return null
        return runCatching {
            ParcelFileDescriptor.open(File(direct), ParcelFileDescriptor.MODE_READ_ONLY)
        }.getOrNull()
    }

    private suspend fun installDirect(
        code: String,
        dir: File,
        tracksDir: String,
        obbUri: Uri?,
        listener: ProgressListener,
        onStage: (Stage) -> Unit,
    ): InstallResult {
        val targetOsw = File(dir, "$code.osw")
        val targetIdx = File(dir, "$code.osw.idx")
        val tmpOsw = File(dir, "$code.osw.tmp")
        val tmpIdx = File(dir, "$code.osw.idx.tmp")
        tmpOsw.delete()
        tmpIdx.delete()
        val source = openSource(code, obbUri) ?: throw InstallException(Failure.NO_ORIGINAL)
        try {
            val outcome = source.use { src ->
                val built = openForWrite(tmpOsw).use { oswPfd ->
                    openForWrite(tmpIdx).use { idxPfd ->
                        onStage(Stage.CLEANING)
                        rebuildInto(src, tracksDir, oswPfd, idxPfd, listener)
                    }
                }
                onStage(Stage.INSTALLING)
                val backup = backupDir(code).apply { mkdirs() }
                val hadOriginal = targetOsw.isFile
                if (hadOriginal && !moveOrCopy(targetOsw, File(backup, "$code.osw"))) {
                    throw IOException("cannot back up the current station")
                }
                if (targetIdx.isFile && !moveOrCopy(targetIdx, File(backup, "$code.osw.idx"))) {
                    throw IOException("cannot back up the current station index")
                }
                File(backup, "state.txt").writeText(if (hadOriginal) "backup" else "created")
                try {
                    renameInto(tmpOsw, targetOsw)
                    renameInto(tmpIdx, targetIdx)
                } catch (error: Throwable) {
                    restoreFromBackup(code, dir)
                    throw error
                }
                built
            }
            return InstallResult(outcome.replaced, outcome.entries, outcome.bytes, outcome.warnings)
        } catch (error: Throwable) {
            tmpOsw.delete()
            tmpIdx.delete()
            throw error
        }
    }

    private suspend fun installTree(
        code: String,
        tree: Uri,
        tracksDir: String,
        obbUri: Uri?,
        listener: ProgressListener,
        onStage: (Stage) -> Unit,
    ): InstallResult {
        val oswRel = "$STREAMS_REL/$code.osw"
        val idxRel = "$STREAMS_REL/$code.osw.idx"
        val tmpOswRel = "$oswRel.tmp"
        val tmpIdxRel = "$idxRel.tmp"
        val tmpOswUri = SafFiles.createFileUnder(context, tree, tmpOswRel)
            ?: throw InstallException(Failure.WRITE_FAILED)
        val tmpIdxUri = SafFiles.createFileUnder(context, tree, tmpIdxRel)
            ?: throw InstallException(Failure.WRITE_FAILED)
        val source = openSource(code, obbUri) ?: throw InstallException(Failure.NO_ORIGINAL)
        try {
            val outcome = source.use { src ->
                val oswPfd = SafFiles.openDescriptor(context, tmpOswUri, "rw")
                    ?: throw InstallException(Failure.WRITE_FAILED)
                oswPfd.use {
                    val idxPfd = SafFiles.openDescriptor(context, tmpIdxUri, "rw")
                        ?: throw InstallException(Failure.WRITE_FAILED)
                    idxPfd.use {
                        onStage(Stage.CLEANING)
                        rebuildInto(src, tracksDir, oswPfd, idxPfd, listener)
                    }
                }
            }
            onStage(Stage.INSTALLING)
            backUpTree(code, tree, oswRel, idxRel)
            SafFiles.deleteUnder(context, tree, oswRel)
            SafFiles.deleteUnder(context, tree, idxRel)
            val moved = SafFiles.renameDocument(context, tmpOswUri, "$code.osw") &&
                SafFiles.renameDocument(context, tmpIdxUri, "$code.osw.idx")
            if (!moved) throw IOException("cannot move the rebuilt station into place")
            return InstallResult(outcome.replaced, outcome.entries, outcome.bytes, outcome.warnings)
        } catch (error: Throwable) {
            SafFiles.deleteUnder(context, tree, tmpOswRel)
            SafFiles.deleteUnder(context, tree, tmpIdxRel)
            throw error
        }
    }

    private suspend fun rebuildInto(
        source: Source,
        tracksDir: String,
        osw: ParcelFileDescriptor,
        idx: ParcelFileDescriptor,
        listener: ProgressListener,
    ): BuildOutcome {
        val result = runGtt {
            withNativeOp { op ->
                when (source) {
                    is Source.Local -> GttNative.oswRebuild(
                        source.osw.fd,
                        source.idx?.fd ?: -1,
                        tracksDir,
                        osw.fd,
                        idx.fd,
                        REPLACE_MIN_BYTES,
                        true,
                        op,
                        listener,
                    )
                    is Source.InObb -> GttNative.oswRebuildFromObb(
                        source.obb.fd,
                        source.entry,
                        tracksDir,
                        osw.fd,
                        idx.fd,
                        REPLACE_MIN_BYTES,
                        true,
                        op,
                        listener,
                    )
                }
            }
        }
        return when (result) {
            is GttResult.Err -> throw translate(result.error)
            is GttResult.Ok -> {
                val outcome = RebuildOutcome.parse(result.value)
                BuildOutcome(outcome.replaced, outcome.entries, outcome.bytes, outcome.warnings)
            }
        }
    }

    /** ENOSPC is a storage problem, not a broken file: say so. */
    private fun translate(error: GttError): Throwable =
        if (error.code == ERROR_NO_SPACE) {
            val free = Storage.freeBytes((streamsDir() ?: context.cacheDir).absolutePath)
            InstallException(Failure.NO_SPACE, freeBytes = free)
        } else {
            BuildFailure("${error.name}: ${error.message}")
        }

    private fun openForWrite(file: File): ParcelFileDescriptor =
        ParcelFileDescriptor.open(
            file,
            ParcelFileDescriptor.MODE_CREATE or
                ParcelFileDescriptor.MODE_READ_WRITE or
                ParcelFileDescriptor.MODE_TRUNCATE,
        )

    private fun moveOrCopy(source: File, target: File): Boolean =
        source.renameTo(target) || runCatching {
            source.copyTo(target, overwrite = true)
            source.delete()
            true
        }.getOrDefault(false)

    private fun renameInto(tmp: File, target: File) {
        if (tmp.renameTo(target)) return
        tmp.copyTo(target, overwrite = true)
        if (!tmp.delete()) ErrorCenter.log("Radio install", "could not delete ${tmp.name}")
    }

    private fun restoreFromBackup(code: String, dir: File) {
        val backup = backupDir(code)
        val state = File(backup, "state.txt")
        if (!state.isFile) return
        val osw = File(backup, "$code.osw")
        if (osw.isFile) moveOrCopy(osw, File(dir, "$code.osw"))
        val idx = File(backup, "$code.osw.idx")
        if (idx.isFile) moveOrCopy(idx, File(dir, "$code.osw.idx"))
        state.delete()
    }

    private fun backUpTree(code: String, tree: Uri, oswRel: String, idxRel: String) {
        val backup = backupDir(code).apply { mkdirs() }
        val hadOriginal = SafFiles.copyUnderToFile(context, tree, oswRel, File(backup, "$code.osw"))
        SafFiles.copyUnderToFile(context, tree, idxRel, File(backup, "$code.osw.idx"))
        File(backup, "state.txt").writeText(if (hadOriginal) "backup" else "created")
    }

    private fun directorySize(dir: File): Long =
        dir.walkBottomUp().filter { it.isFile }.sumOf { it.length() }

    private companion object {
        const val REPLACE_MIN_BYTES = 800L * 1024L
        const val ERROR_NO_SPACE = 19
        const val STREAMS_REL = "audio/STREAMS"
        val TEMP_SUFFIXES = listOf(".osw.tmp", ".osw.idx.tmp")
        val STREAMS_DIRS = listOf(
            "/storage/emulated/0/Android/data/${GamePaths.PACKAGE}/files/audio/STREAMS",
            "/sdcard/Android/data/${GamePaths.PACKAGE}/files/audio/STREAMS",
        )

        fun isTempName(name: String): Boolean = TEMP_SUFFIXES.any { name.endsWith(it) }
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
