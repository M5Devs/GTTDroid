/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.Context
import android.net.Uri
import android.os.Build
import android.os.ParcelFileDescriptor
import com.m5dev.gttdroid.domain.AudioTarget
import com.m5dev.gttdroid.domain.InstallEstimate
import com.m5dev.gttdroid.domain.ObbStationHit
import com.m5dev.gttdroid.domain.StationAudioProfile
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

    /**
     * Reasons the UI turns into a localised sentence and, where it applies, a
     * working "grant access" action:
     * - PERMISSION: the runtime WRITE_EXTERNAL_STORAGE grant is missing (API <= 29)
     * - BLOCKED: the ROM/Android refused `Android/data` even with the grant
     * - SHIZUKU: the shell copy was attempted and failed
     */
    enum class Failure { NO_ORIGINAL, PERMISSION, BLOCKED, SHIZUKU, WRITE_FAILED, NO_SPACE }

    class InstallException(
        val failure: Failure,
        val neededBytes: Long = 0,
        val freeBytes: Long = 0,
        /** Exact target/OS/permission/mkdirs/errno lines shown under the banner. */
        val diagnostics: String? = null,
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

    /**
     * Backup for the Shizuku path. The shell cannot be relied on to write into
     * this app's private folder, but it can write to the app's own external
     * folder, which is on the same volume as the game.
     */
    private fun shizukuBackupDir(code: String): File = File(
        context.getExternalFilesDir(null) ?: context.filesDir,
        "station_backup/$code",
    )

    /** True only for stations this app installed (backup marker present). */
    fun isInstalled(code: String): Boolean =
        File(backupDir(code), "state.txt").isFile ||
            File(shizukuBackupDir(code), "state.txt").isFile

    /**
     * Bytes a backup would cost when the target cannot be written directly:
     * the SAF and Shizuku paths both keep a copy.
     */
    fun backupBytes(code: String): Long {
        if (streamsDir() != null) return 0L
        val tree = treeUri()
        if (tree != null) {
            val osw = SafFiles.findUnder(context, tree, "$STREAMS_REL/$code.osw")
                ?.let { SafFiles.size(context, it) } ?: 0L
            val idx = SafFiles.findUnder(context, tree, "$STREAMS_REL/$code.osw.idx")
                ?.let { SafFiles.size(context, it) } ?: 0L
            if (osw + idx > 0L) return osw.coerceAtLeast(0L) + idx.coerceAtLeast(0L)
        }
        val streams = StorageAccess.streamsDir()
        val osw = File(streams, "$code.osw").length()
        val idx = File(streams, "$code.osw.idx").length()
        return osw.coerceAtLeast(0L) + idx.coerceAtLeast(0L)
    }

    private fun treeUri(): Uri? = prefs.gameFilesUri?.let { Uri.parse(it) }

    /**
     * Size of the archive an install would write, or null without a source.
     * Byte exact, unless [target] needs conversion and the tracks are not at
     * the slot format already: then it is an estimate and says so.
     */
    suspend fun estimate(
        code: String,
        tracksDir: String,
        obbUri: Uri?,
        target: AudioTarget = AudioTarget.Auto,
    ): InstallEstimate? =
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
                                target.nativeRate,
                                target.nativeChannels,
                                op,
                            )
                            is Source.InObb -> GttNative.oswEstimateFromObb(
                                src.obb.fd,
                                src.entry,
                                tracksDir,
                                REPLACE_MIN_BYTES,
                                target.nativeRate,
                                target.nativeChannels,
                                op,
                            )
                        }
                    }
                }
                (result as? GttResult.Ok)?.value?.let(InstallEstimate::parse)
            }
        }

    /**
     * The format the station's music slots play at, read from the head of each
     * slot. Null when the station cannot be opened.
     */
    suspend fun stationProfile(code: String, obbUri: Uri?): StationAudioProfile? =
        withContext(Dispatchers.IO) {
            val source = openSource(code, obbUri) ?: return@withContext null
            source.use { src ->
                val result = runGtt {
                    withNativeOp { op ->
                        when (src) {
                            is Source.Local -> GttNative.oswProfile(
                                src.osw.fd,
                                src.idx?.fd ?: -1,
                                REPLACE_MIN_BYTES,
                                op,
                            )
                            is Source.InObb -> GttNative.oswProfileFromObb(
                                src.obb.fd,
                                src.entry,
                                REPLACE_MIN_BYTES,
                                op,
                            )
                        }
                    }
                }
                when (result) {
                    is GttResult.Ok -> StationAudioProfile.parse(result.value)
                    is GttResult.Err -> null
                }
            }
        }

    /**
     * @param tracksDir folder with the user's audio, already scanned.
     * @param obbUri user-picked OBB, used when the station file is not in
     *   STREAMS yet (Android 11+ cannot open `Android/obb` by path).
     * @param mode how the archive reaches the game folder. The screen starts
     *   from `StorageReport.preferred` and lets the user switch.
     * @param target audio format for the replaced slots; [AudioTarget.Auto]
     *   follows the station, which is what stops tracks playing slow.
     */
    suspend fun apply(
        code: String,
        tracksDir: String,
        obbUri: Uri?,
        mode: StorageMode,
        target: AudioTarget = AudioTarget.Auto,
        onStage: (Stage) -> Unit,
        onProgress: (Long, Long) -> Unit,
    ): InstallResult = withContext(Dispatchers.IO) {
        onStage(Stage.EXTRACTING)
        val estimate = estimate(code, tracksDir, obbUri, target)
            ?: throw InstallException(Failure.NO_ORIGINAL)
        /* Leftovers from an earlier run would hide free space, but the staging
         * folder of *this* install lives in the cache too: only the parts that
         * cannot be the current selection are swept. */
        cleanStaleTemp(keep = tracksDir)
        val streams = StorageAccess.streamsDir()
        /* The game lives on the shared volume even when the path is blocked,
         * so ask the volume, not our private folder. */
        val free = listOf(
            streams.absolutePath,
            "/storage/emulated/0",
            context.filesDir.absolutePath,
        ).map { Storage.freeBytes(it) }.firstOrNull { it > 0 } ?: -1L
        val needed = estimate.totalBytes + if (mode != StorageMode.DIRECT) backupBytes(code) else 0L
        if (!hasEnoughSpace(free, needed)) {
            throw InstallException(Failure.NO_SPACE, needed, free)
        }

        val listener = ProgressListener { done, total -> onProgress(done, total) }
        try {
            when (mode) {
                StorageMode.DIRECT -> {
                    /* Probe before rebuilding: a missing grant or a ROM block
                     * must be a sentence, not a half-written archive. */
                    val probe = StorageAccess.probe(streams, "$code.probe")
                    if (!probe.ok) throw writeBlocked(streams, probe)
                    installDirect(code, streams, tracksDir, obbUri, target, listener, onStage)
                }
                StorageMode.SHIZUKU ->
                    installShizuku(code, tracksDir, obbUri, target, listener, onStage)
                StorageMode.SAF -> {
                    val tree = treeUri() ?: throw writeBlocked(streams, null)
                    installTree(code, tree, tracksDir, obbUri, target, listener, onStage)
                }
            }
        } catch (error: InstallException) {
            throw error
        } catch (error: Throwable) {
            ErrorCenter.report("Radio install", error)
            throw InstallException(
                Failure.WRITE_FAILED,
                diagnostics = writeDiagnostics(streams) + "\nexception=" +
                    ErrorCenter.describe(error),
            )
        }
    }

    /** The exact lines the user, or a bug report, needs to see. */
    private fun writeDiagnostics(dir: File, probe: WriteProbe? = null): String = buildString {
        appendLine("target=${dir.absolutePath}")
        appendLine("sdk=${Build.VERSION.SDK_INT} legacy=${StorageAccess.isLegacyStorage()}")
        appendLine(
            "writePermission=${StorageAccess.hasPermission(context, StorageAccess.WRITE)}" +
                " declared=${StorageAccess.declaresWrite(Build.VERSION.SDK_INT)}",
        )
        if (probe != null) appendLine(probe.describe())
        appendLine("shizuku=${ShizukuSupport.state(context)} shell=${ShizukuSupport.shellReady()}")
        appendLine("safTree=${treeUri() != null}")
    }.trimEnd()

    private fun writeBlocked(dir: File, probe: WriteProbe?): InstallException {
        val sdk = Build.VERSION.SDK_INT
        val missingGrant = sdk <= 29 && StorageAccess.declaresWrite(sdk) &&
            !StorageAccess.hasPermission(context, StorageAccess.WRITE)
        return InstallException(
            if (missingGrant) Failure.PERMISSION else Failure.BLOCKED,
            diagnostics = writeDiagnostics(dir, probe),
        )
    }

    /**
     * Keeps only what a revert needs, and nothing when the OBB can serve.
     *
     * Called after the new station is in place, so a failed install still has
     * its copy and its `backup` marker for the rollback path.
     */
    private suspend fun recordRevert(
        code: String,
        backup: File,
        hadOriginal: Boolean,
        obbUri: Uri?,
    ) {
        val fromObb = hadOriginal && runCatching {
            openFromObb(code, obbUri)?.use { true } ?: false
        }.getOrDefault(false)
        if (fromObb) {
            File(backup, "$code.osw").delete()
            File(backup, "$code.osw.idx").delete()
        }
        File(backup, "state.txt").writeText(Revert.marker(hadOriginal, fromObb))
    }

    /**
     * Writes the station out of the OBB into cache scratch so the ordinary
     * write paths can put it back. Deleted by the caller, and swept at the
     * next start if the process dies first.
     */
    private suspend fun extractOriginal(code: String, obbUri: Uri?): File? {
        val scratch = File(context.cacheDir, "restore-$code")
        scratch.deleteRecursively()
        if (!scratch.mkdirs()) return null
        val out = File(scratch, "$code.osw")
        val descriptor = obbDescriptor(obbUri) ?: return null
        descriptor.use { obb ->
            val hit = findInObb(obb.fd, code) ?: return null
            val entry = hit.name
            if (!hit.found || entry == null) return null
            val result = runCatching {
                openForWrite(out).use { pfd ->
                    runGtt {
                        withNativeOp { op ->
                            GttNative.zipExtract(obb.fd, entry, pfd.fd, op, null)
                        }
                    }
                }
            }.getOrNull() ?: return null
            if (result is GttResult.Err) {
                ErrorCenter.log("Radio restore", "cannot extract $entry: ${result.error.message}")
                return null
            }
        }
        return out.takeIf { it.length() > 0L }
    }

    /**
     * Copies the untouched originals back, or removes the files we created.
     * Works for all three paths: direct, Shizuku and SAF, and for both kinds
     * of original: a kept copy or a re-extraction from the OBB.
     */
    suspend fun restore(code: String, obbUri: Uri? = null): Boolean = withContext(Dispatchers.IO) {
        val backup = listOf(backupDir(code), shizukuBackupDir(code))
            .firstOrNull { File(it, "state.txt").isFile }
            ?: return@withContext false
        val state = File(backup, "state.txt")
        val target = streamsDir()
        val targetDir = StorageAccess.streamsDir()
        val tree = treeUri()
        val shell = ShizukuSupport.shellReady()
        val oswRel = "$STREAMS_REL/$code.osw"
        val idxRel = "$STREAMS_REL/$code.osw.idx"
        try {
            val marker = state.readText().trim()
            val fromObb = marker.startsWith(Revert.OBB)
            val osw = if (fromObb) {
                extractOriginal(code, obbUri) ?: return@withContext false
            } else {
                File(backup, "$code.osw")
            }
            val keptOriginal = marker.startsWith(Revert.COPY) || fromObb
            val idx = File(backup, "$code.osw.idx").takeIf { !fromObb }
            val ok = when {
                keptOriginal && !osw.isFile -> false
                keptOriginal -> when {
                    target != null -> moveOrCopy(osw, File(target, "$code.osw")) &&
                        if (idx?.isFile == true) {
                            moveOrCopy(idx, File(target, "$code.osw.idx"))
                        } else {
                            File(target, "$code.osw.idx").delete()
                        }
                    shell -> ShizukuSupport.copyFileVerified(
                        osw.path,
                        File(targetDir, "$code.osw").path,
                    ) == null && if (idx?.isFile == true) {
                        ShizukuSupport.copyFileVerified(
                            idx.path,
                            File(targetDir, "$code.osw.idx").path,
                        ) == null
                    } else {
                        runCatching {
                            ShizukuSupport.removeFile(File(targetDir, "$code.osw.idx").path)
                        }.isSuccess
                    }
                    tree != null -> SafFiles.writeFileUnder(context, tree, oswRel, osw) &&
                        if (idx?.isFile == true) {
                            SafFiles.writeFileUnder(context, tree, idxRel, idx)
                        } else {
                            SafFiles.deleteUnder(context, tree, idxRel)
                        }
                    else -> false
                }
                else -> when {
                    /* No original existed: our files are the override. */
                    target != null -> {
                        File(target, "$code.osw").delete()
                        File(target, "$code.osw.idx").delete()
                        true
                    }
                    shell -> {
                        ShizukuSupport.removeFile(File(targetDir, "$code.osw").path)
                        ShizukuSupport.removeFile(File(targetDir, "$code.osw.idx").path)
                        true
                    }
                    tree != null -> SafFiles.deleteUnder(context, tree, oswRel) &&
                        SafFiles.deleteUnder(context, tree, idxRel)
                    else -> false
                }
            }
            if (ok) backup.deleteRecursively()
            ok
        } catch (error: Throwable) {
            ErrorCenter.report("Radio restore", error)
            false
        } finally {
            /* The re-extracted original is scratch: 60 MB that must not stay. */
            File(context.cacheDir, "restore-$code").deleteRecursively()
        }
    }

    /**
     * Removes GTTDroid's own scratch: every cache tree [Scratch] owns, the
     * staging folder, `*.osw.tmp` next to the station and SAF `.tmp`
     * documents. Never touches music, saves or the game's OBB. Returns the
     * number of bytes reclaimed.
     */
    fun cleanStaleTemp(keep: String? = null): Long {
        var freed = Scratch.sweep(context, keep = keep)
        streamsDir()?.listFiles()?.forEach { file ->
            if (isTempName(file.name)) {
                freed += file.length()
                file.delete()
            }
        }
        treeUri()?.let { tree ->
            freed += SafFiles.deleteTempUnder(context, tree, STREAMS_REL, TEMP_SUFFIXES)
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

    /**
     * Re-reads the archive that was just placed and refuses to call it a
     * success unless the game will actually find the new tracks in it.
     *
     * Two things used to pass silently and leave vanilla radio playing: a
     * rebuild that replaced no slot, and a conversion that decoded only part
     * of a track. Both are hard failures in gtt-core now; this catches the
     * third case, where the file landed but is not the archive we built
     * (truncated, wrong index, slots that no longer decode). Cheap: it reads
     * the first frame of each replaced slot only.
     */
    private suspend fun verifyInstalled(osw: File, idx: File, outcome: BuildOutcome) {
        if (outcome.replaced <= 0) {
            throw InstallException(Failure.WRITE_FAILED)
        }
        if (!osw.isFile || osw.length() <= 0L) {
            throw InstallException(Failure.WRITE_FAILED, diagnostics = "missing ${osw.name}")
        }
        if (!idx.isFile || idx.length() < 4L) {
            throw InstallException(Failure.WRITE_FAILED, diagnostics = "missing ${idx.name}")
        }
        if (outcome.bytes > 0 && osw.length() != outcome.bytes) {
            throw InstallException(
                Failure.WRITE_FAILED,
                diagnostics = "${osw.name} is ${osw.length()} bytes, wrote ${outcome.bytes}",
            )
        }
        val profile = profileOf(osw, idx) ?: throw InstallException(
            Failure.WRITE_FAILED,
            diagnostics = "${osw.name} does not reopen as a station",
        )
        if (!profile.found || profile.slotsParsed < outcome.replaced) {
            throw InstallException(
                Failure.WRITE_FAILED,
                diagnostics = "${profile.slotsParsed} of ${outcome.replaced} slots decode",
            )
        }
    }

    /** Reads the station profile straight from a file pair on disk. */
    private suspend fun profileOf(osw: File, idx: File): StationAudioProfile? = runCatching {
        val oswPfd = ParcelFileDescriptor.open(osw, ParcelFileDescriptor.MODE_READ_ONLY)
        try {
            val idxPfd = ParcelFileDescriptor.open(idx, ParcelFileDescriptor.MODE_READ_ONLY)
            try {
                val result = runGtt {
                    withNativeOp { op ->
                        GttNative.oswProfile(oswPfd.fd, idxPfd.fd, REPLACE_MIN_BYTES, op)
                    }
                }
                (result as? GttResult.Ok)?.let { StationAudioProfile.parse(it.value) }
            } finally {
                idxPfd.close()
            }
        } finally {
            oswPfd.close()
        }
    }.getOrNull()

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
    /**
     * The station the game plays, for reading *and* for profiling.
     *
     * The OBB is tried first on purpose: `files/audio/STREAMS/<CODE>.osw` may
     * already be our own output from an earlier Apply, and feeding that back
     * in carries its drift forward (slots we rewrote, a format that shrank a
     * step each time) until the game plays the track at the wrong speed. The
     * local copy is only the fallback for phones where the OBB cannot be
     * opened.
     */
    private suspend fun openSource(code: String, obbUri: Uri?): Source? {
        openFromObb(code, obbUri)?.let { return it }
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
        return null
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
        audioTarget: AudioTarget,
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
                        rebuildInto(src, tracksDir, oswPfd, idxPfd, audioTarget, listener)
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
                File(backup, "state.txt").writeText(
                    if (hadOriginal) Revert.COPY else Revert.CREATED,
                )
                try {
                    renameInto(tmpOsw, targetOsw)
                    renameInto(tmpIdx, targetIdx)
                } catch (error: Throwable) {
                    restoreFromBackup(code, dir)
                    throw error
                }
                recordRevert(code, backup, hadOriginal, obbUri)
                try {
                    verifyInstalled(targetOsw, targetIdx, built)
                } catch (error: Throwable) {
                    /* Leave no archive rather than a broken one: without a
                     * station file the game plays the copy inside the OBB. */
                    targetOsw.delete()
                    targetIdx.delete()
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

    /**
     * Builds into this app's private staging folder and places the archive with
     * the Shizuku shell. Used when `Android/data` is not writable through a
     * plain path (Android 11+, or a ROM that blocks it on API 29 as well).
     */
    private suspend fun installShizuku(
        code: String,
        tracksDir: String,
        obbUri: Uri?,
        audioTarget: AudioTarget,
        listener: ProgressListener,
        onStage: (Stage) -> Unit,
    ): InstallResult {
        val target = StorageAccess.streamsDir()
        if (!ShizukuSupport.shellReady()) {
            throw InstallException(
                Failure.SHIZUKU,
                diagnostics = writeDiagnostics(target) + "\nshell=unavailable",
            )
        }
        val stage = File(context.filesDir, "station_stage/$code").apply {
            deleteRecursively()
            mkdirs()
        }
        val stageOsw = File(stage, "$code.osw")
        val stageIdx = File(stage, "$code.osw.idx")
        val source = openSource(code, obbUri) ?: throw InstallException(Failure.NO_ORIGINAL)
        val outcome = try {
            source.use { src ->
                openForWrite(stageOsw).use { oswPfd ->
                    openForWrite(stageIdx).use { idxPfd ->
                        onStage(Stage.CLEANING)
                        rebuildInto(src, tracksDir, oswPfd, idxPfd, audioTarget, listener)
                    }
                }
            }
        } catch (error: Throwable) {
            stage.deleteRecursively()
            throw error
        }

        onStage(Stage.INSTALLING)
        val targetOsw = File(target, "$code.osw")
        val targetIdx = File(target, "$code.osw.idx")
        val hadOriginal = ShizukuSupport.runShellQuoted("test", "-f", targetOsw.path) == 0
        if (hadOriginal) {
            val backup = shizukuBackupDir(code).apply { mkdirs() }
            val copyError = ShizukuSupport.copyFileVerified(
                targetOsw.path,
                File(backup, "$code.osw").path,
            )
            if (copyError != null) {
                /* Never touch the game folder when the original is not safe. */
                stage.deleteRecursively()
                throw InstallException(
                    Failure.SHIZUKU,
                    diagnostics = writeDiagnostics(target) + "\nbackup=$copyError",
                )
            }
            ShizukuSupport.copyFileVerified(targetIdx.path, File(backup, "$code.osw.idx").path)
        }

        val failure = ShizukuSupport.copyFileVerified(stageOsw.path, targetOsw.path)
            ?: ShizukuSupport.copyFileVerified(stageIdx.path, targetIdx.path)
        stage.deleteRecursively()
        if (failure != null) {
            throw InstallException(
                Failure.SHIZUKU,
                diagnostics = writeDiagnostics(target) + "\ncopy=$failure",
            )
        }
        val backup = shizukuBackupDir(code).apply { mkdirs() }
        recordRevert(code, backup, hadOriginal, obbUri)
        /* The shell copy is checksummed, but the archive itself is only proven
         * when it can be reopened; skip quietly when the ROM hides the file. */
        if (targetOsw.canRead() && targetIdx.canRead()) {
            try {
                verifyInstalled(targetOsw, targetIdx, outcome)
            } catch (error: Throwable) {
                ShizukuSupport.runShellQuoted("rm", "-f", targetOsw.path)
                ShizukuSupport.runShellQuoted("rm", "-f", targetIdx.path)
                throw error
            }
        } else if (outcome.replaced <= 0 || outcome.bytes <= 0L) {
            throw InstallException(Failure.WRITE_FAILED)
        }
        return InstallResult(outcome.replaced, outcome.entries, outcome.bytes, outcome.warnings)
    }

    private suspend fun installTree(
        code: String,
        tree: Uri,
        tracksDir: String,
        obbUri: Uri?,
        audioTarget: AudioTarget,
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
                        rebuildInto(src, tracksDir, oswPfd, idxPfd, audioTarget, listener)
                    }
                }
            }
            onStage(Stage.INSTALLING)
            val hadOriginal = backUpTree(code, tree, oswRel, idxRel)
            SafFiles.deleteUnder(context, tree, oswRel)
            SafFiles.deleteUnder(context, tree, idxRel)
            val moved = SafFiles.renameDocument(context, tmpOswUri, "$code.osw") &&
                SafFiles.renameDocument(context, tmpIdxUri, "$code.osw.idx")
            if (!moved) throw IOException("cannot move the rebuilt station into place")
            if (outcome.replaced <= 0 || outcome.bytes <= 0L) {
                throw InstallException(Failure.WRITE_FAILED)
            }
            recordRevert(code, backupDir(code), hadOriginal, obbUri)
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
        audioTarget: AudioTarget,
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
                        audioTarget.nativeRate,
                        audioTarget.nativeChannels,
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
                        audioTarget.nativeRate,
                        audioTarget.nativeChannels,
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
            val free = Storage.freeBytes(StorageAccess.streamsDir().absolutePath)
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

    private fun backUpTree(code: String, tree: Uri, oswRel: String, idxRel: String): Boolean {
        val backup = backupDir(code).apply { mkdirs() }
        val hadOriginal = SafFiles.copyUnderToFile(context, tree, oswRel, File(backup, "$code.osw"))
        SafFiles.copyUnderToFile(context, tree, idxRel, File(backup, "$code.osw.idx"))
        File(backup, "state.txt").writeText(
            if (hadOriginal) Revert.COPY else Revert.CREATED,
        )
        return hadOriginal
    }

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
