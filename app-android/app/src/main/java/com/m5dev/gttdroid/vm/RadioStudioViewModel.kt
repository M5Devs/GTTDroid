/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.vm

import android.app.Application
import android.net.Uri
import android.os.ParcelFileDescriptor
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.m5dev.gttdroid.data.Prefs
import com.m5dev.gttdroid.data.PathCheck
import com.m5dev.gttdroid.data.PathReport
import com.m5dev.gttdroid.data.SafFiles
import com.m5dev.gttdroid.data.Storage
import com.m5dev.gttdroid.domain.AudioIssue
import com.m5dev.gttdroid.domain.AudioProbe
import com.m5dev.gttdroid.domain.PackOutcome
import com.m5dev.gttdroid.domain.RadioDiff
import com.m5dev.gttdroid.domain.ScanReport
import com.m5dev.gttdroid.domain.TrackInfo
import com.m5dev.gttdroid.domain.hasEnoughSpace
import com.m5dev.gttdroid.domain.progressFraction
import com.m5dev.gttdroid.native.GttNative
import com.m5dev.gttdroid.native.GttResult
import com.m5dev.gttdroid.native.ProgressListener
import com.m5dev.gttdroid.native.runGtt
import com.m5dev.gttdroid.native.withNativeOp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

data class TrackRow(
    val info: TrackInfo,
    val probe: AudioProbe?,
    val issues: List<AudioIssue>,
)

data class StudioUi(
    val sourcePath: String = "",
    val tracks: List<TrackRow> = emptyList(),
    val warnings: List<String> = emptyList(),
    val busy: Boolean = false,
    val progress: Float? = null,
    val message: String? = null,
    val error: String? = null,
    val outputPath: String? = null,
    val idxPath: String? = null,
    val backupPath: String? = null,
    val outcome: PackOutcome? = null,
    val diff: RadioDiff? = null,
    val checking: Boolean = false,
    val pathReport: PathReport? = null,
    val pickerFallback: Boolean = false,
)

class RadioStudioViewModel(application: Application) : AndroidViewModel(application) {
    private val prefs = Prefs(application)
    private val manifestFile = File(application.filesDir, "radio_manifest.txt")
    private val _ui = MutableStateFlow(StudioUi())
    val ui: StateFlow<StudioUi> = _ui.asStateFlow()
    private var job: Job? = null

    init {
        val saved = prefs.studioFolder
        if (saved.isNotBlank()) {
            _ui.update { it.copy(sourcePath = saved) }
            detectChanges()
        }
    }

    fun cancel() {
        job?.cancel()
    }

    /** Called when the screen opens; refreshes the change banner cheaply. */
    fun onOpen() {
        if (_ui.value.sourcePath.isBlank()) {
            val saved = prefs.studioFolder
            if (saved.isNotBlank()) {
                _ui.update { it.copy(sourcePath = saved) }
            }
        }
        if (_ui.value.sourcePath.isNotBlank()) {
            detectChanges()
        }
    }

    /** Manifest-only diff: no audio probing, no packing. */
    fun detectChanges() {
        val path = _ui.value.sourcePath
        if (path.isBlank()) {
            return
        }
        job = viewModelScope.launch {
            _ui.update { it.copy(checking = true) }
            val diff = detectInternal(path)
            _ui.update {
                it.copy(
                    checking = false,
                    diff = diff,
                    error = diff?.error ?: it.error,
                )
            }
        }
    }

    private suspend fun detectInternal(
        path: String,
        writeManifest: Boolean = false,
    ): RadioDiff? {
        val result = withContext(Dispatchers.IO) {
            runGtt {
                RadioDiff.parse(
                    GttNative.radioRescan(
                        path,
                        manifestFile.absolutePath,
                        true,
                        writeManifest,
                    ),
                )
            }
        }
        return when (result) {
            is GttResult.Ok -> result.value
            is GttResult.Err -> null
        }
    }

    fun importTree(uri: Uri) {
        job = viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null, message = null, pickerFallback = false) }
            val destination = File(
                getApplication<Application>().cacheDir,
                "studio/${System.currentTimeMillis()}",
            )
            val copy = withContext(Dispatchers.IO) {
                SafFiles.copyTree(getApplication(), uri, destination)
            }
            if (copy.files.isEmpty()) {
                /* ColorOS and some document providers hand back a URI that is
                 * not a tree: offer the direct path instead of failing. */
                _ui.update {
                    it.copy(
                        busy = false,
                        pickerFallback = true,
                        error = copy.error ?: "No files could be read from the picked folder",
                    )
                }
                return@launch
            }
            scanInternal(destination.absolutePath)
            if (copy.error != null) {
                _ui.update { it.copy(message = copy.error) }
            }
        }
    }

    fun scan(path: String) {
        job = viewModelScope.launch { scanInternal(path) }
    }

    /** Direct-path fallback: validates a typed path without touching SAF. */
    fun validatePath(path: String = _ui.value.sourcePath) {
        _ui.update { it.copy(pathReport = PathCheck.inspect(path), error = null) }
    }

    /** Adopts a typed or quick-picked path and scans it in place. */
    fun usePath(path: String) {
        val report = PathCheck.inspect(path)
        _ui.update { it.copy(sourcePath = path, pathReport = report, pickerFallback = false) }
        if (report.audioFiles > 0) {
            scan(path)
        } else {
            _ui.update { it.copy(error = report.message) }
        }
    }

    /** Called by the UI when a picker could not be launched at all. */
    fun pickerFailed(message: String) {
        _ui.update { it.copy(pickerFallback = true, error = message) }
    }

    private suspend fun scanInternal(path: String) {
        prefs.studioFolder = path
        _ui.update { it.copy(busy = true, error = null, sourcePath = path, tracks = emptyList()) }
        val report = withContext(Dispatchers.IO) {
            runGtt { ScanReport.parse(GttNative.radioScan(path, true)) }
        }
        when (report) {
            is GttResult.Err -> _ui.update {
                it.copy(busy = false, error = "${report.error.name}: ${report.error.message}")
            }
            is GttResult.Ok -> {
                val parsed = report.value
                if (parsed.error != null) {
                    _ui.update { it.copy(busy = false, error = parsed.error) }
                    return
                }
                val rows = withContext(Dispatchers.IO) { parsed.tracks.map { probeTrack(it) } }
                _ui.update {
                    it.copy(
                        busy = false,
                        tracks = rows,
                        warnings = parsed.warnings,
                        message = "${rows.size} tracks",
                    )
                }
                val diff = detectInternal(path)
                _ui.update { it.copy(diff = diff) }
            }
        }
    }

    private fun probeTrack(info: TrackInfo): TrackRow {
        val probe = runCatching {
            ParcelFileDescriptor.open(File(info.path), ParcelFileDescriptor.MODE_READ_ONLY).use { pfd ->
                AudioProbe.parse(GttNative.audioProbe(pfd.fd, info.name))
            }
        }.getOrNull()
        return TrackRow(info, probe, probe?.issues(info.name) ?: emptyList())
    }

    fun pack() {
        job = viewModelScope.launch { packInternal() }
    }

    /**
     * One-tap "Scan & Update Radio": diff first, then rescan and repack only
     * when the folder actually changed (Vanilla OSW repack only when needed).
     */
    fun updateRadio() {
        job = viewModelScope.launch {
            val path = _ui.value.sourcePath
            if (path.isBlank()) {
                _ui.update { it.copy(error = "Pick a folder with audio files first") }
                return@launch
            }
            _ui.update { it.copy(checking = true, error = null, message = null) }
            val diff = detectInternal(path)
            if (diff == null || !diff.changed) {
                _ui.update {
                    it.copy(
                        checking = false,
                        diff = diff,
                        message = "Radio is up to date",
                    )
                }
                return@launch
            }
            _ui.update { it.copy(checking = false) }
            scanInternal(path)
            packInternal()
        }
    }

    private suspend fun packInternal(): Boolean {
        val state = _ui.value
        if (state.sourcePath.isBlank() || state.tracks.isEmpty()) {
            _ui.update { it.copy(error = "Pick a folder with audio files first") }
            return false
        }
        _ui.update { it.copy(busy = true, error = null, progress = 0f, message = null) }
        val context = getApplication<Application>()
        val outputDir = File(context.getExternalFilesDir(null) ?: context.filesDir, "GTTDroid/out")
        outputDir.mkdirs()
        val base = File(state.sourcePath).name.ifBlank { "GTTD" }
        val oswFile = File(outputDir, "$base.osw")
        val idxFile = File(outputDir, "$base.osw.idx")

        val needed = state.tracks.sumOf { it.info.size }
        val free = Storage.freeBytesFor(oswFile)
        if (!hasEnoughSpace(free, needed)) {
            _ui.update {
                it.copy(
                    busy = false,
                    progress = null,
                    error = "Not enough free space: need ${needed / (1024 * 1024)} MB",
                )
            }
            return false
        }

        var backup: File? = null
        if (oswFile.exists()) {
            backup = File(outputDir, "$base.osw.bak")
            withContext(Dispatchers.IO) {
                oswFile.copyTo(backup, overwrite = true)
                if (idxFile.exists()) {
                    idxFile.copyTo(File(outputDir, "$base.osw.idx.bak"), overwrite = true)
                }
            }
        }

        val listener = ProgressListener { done, total ->
            _ui.update { it.copy(progress = progressFraction(done, total)) }
        }
        val result = runGtt {
            withNativeOp { op ->
                ParcelFileDescriptor.open(
                    oswFile,
                    ParcelFileDescriptor.MODE_CREATE or
                        ParcelFileDescriptor.MODE_READ_WRITE or
                        ParcelFileDescriptor.MODE_TRUNCATE,
                ).use { oswPfd ->
                    ParcelFileDescriptor.open(
                        idxFile,
                        ParcelFileDescriptor.MODE_CREATE or
                            ParcelFileDescriptor.MODE_READ_WRITE or
                            ParcelFileDescriptor.MODE_TRUNCATE,
                    ).use { idxPfd ->
                        PackOutcome.parse(
                            GttNative.oswPackDir(
                                state.sourcePath,
                                oswPfd.fd,
                                idxPfd.fd,
                                op,
                                listener,
                            ),
                        )
                    }
                }
            }
        }
        return when (result) {
            is GttResult.Err -> {
                _ui.update {
                    it.copy(
                        busy = false,
                        progress = null,
                        error = "${result.error.name}: ${result.error.message}",
                    )
                }
                false
            }
            is GttResult.Ok -> {
                /* The pack succeeded: this folder is now the synced baseline. */
                val synced = detectInternal(state.sourcePath, writeManifest = true)
                _ui.update {
                    it.copy(
                        busy = false,
                        progress = 1f,
                        outputPath = oswFile.absolutePath,
                        idxPath = idxFile.absolutePath,
                        backupPath = backup?.absolutePath,
                        outcome = result.value,
                        message = "Packed ${result.value.count} tracks (${result.value.bytes} bytes)",
                        warnings = result.value.warnings,
                        diff = synced,
                    )
                }
                true
            }
        }
    }

    fun restoreBackup() {
        val state = _ui.value
        val output = state.outputPath ?: return
        val backup = File("$output.bak")
        if (!backup.exists()) {
            _ui.update { it.copy(error = "No backup to restore") }
            return
        }
        job = viewModelScope.launch {
            withContext(Dispatchers.IO) {
                backup.copyTo(File(output), overwrite = true)
                val idxBackup = File("$output.idx.bak")
                if (idxBackup.exists()) {
                    idxBackup.copyTo(File("$output.idx"), overwrite = true)
                }
            }
            _ui.update { it.copy(message = "Original archive restored", error = null) }
        }
    }

    fun exportToTree(treeUri: Uri) {
        val state = _ui.value
        val osw = state.outputPath ?: return
        val idx = state.idxPath ?: return
        job = viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null) }
            val ok = withContext(Dispatchers.IO) {
                val context = getApplication<Application>()
                val oswUri =
                    SafFiles.createFileInTree(context, treeUri, File(osw).name, "application/zip")
                val idxUri = SafFiles.createFileInTree(
                    context,
                    treeUri,
                    File(idx).name,
                    "application/octet-stream",
                )
                if (oswUri == null || idxUri == null) {
                    false
                } else {
                    SafFiles.copyFileToUri(context, File(osw), oswUri) &&
                        SafFiles.copyFileToUri(context, File(idx), idxUri)
                }
            }
            _ui.update {
                it.copy(
                    busy = false,
                    message = if (ok) "Exported to the selected folder" else null,
                    error = if (ok) null else "Export failed",
                )
            }
        }
    }
}
