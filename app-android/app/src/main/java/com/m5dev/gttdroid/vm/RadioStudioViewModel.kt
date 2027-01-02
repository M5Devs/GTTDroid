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
import android.system.Os
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.PathCheck
import com.m5dev.gttdroid.data.PathReport
import com.m5dev.gttdroid.data.Prefs
import com.m5dev.gttdroid.data.RadioInstaller
import com.m5dev.gttdroid.data.SafFiles
import com.m5dev.gttdroid.data.Scratch
import com.m5dev.gttdroid.data.ShizukuSupport
import com.m5dev.gttdroid.data.Storage
import com.m5dev.gttdroid.data.StorageAccess
import com.m5dev.gttdroid.data.StorageMode
import com.m5dev.gttdroid.data.StorageReport
import com.m5dev.gttdroid.domain.AudioFormat
import com.m5dev.gttdroid.domain.AudioMatch
import com.m5dev.gttdroid.domain.AudioProbe
import com.m5dev.gttdroid.domain.AudioTarget
import com.m5dev.gttdroid.domain.DEFAULT_STATION_CODE
import com.m5dev.gttdroid.domain.GTA_STATIONS
import com.m5dev.gttdroid.domain.PackOutcome
import com.m5dev.gttdroid.domain.RadioDiff
import com.m5dev.gttdroid.domain.RefreshDebouncer
import com.m5dev.gttdroid.domain.ScanReport
import com.m5dev.gttdroid.domain.SpacePlan
import com.m5dev.gttdroid.domain.StationAudioProfile
import com.m5dev.gttdroid.domain.TrackInfo
import com.m5dev.gttdroid.domain.TrackState
import com.m5dev.gttdroid.domain.progressFraction
import com.m5dev.gttdroid.domain.spacePlan
import com.m5dev.gttdroid.domain.stationByCode
import com.m5dev.gttdroid.domain.stationOrDefault
import com.m5dev.gttdroid.domain.trackState
import com.m5dev.gttdroid.native.GttNative
import com.m5dev.gttdroid.native.GttResult
import com.m5dev.gttdroid.native.ProgressListener
import com.m5dev.gttdroid.native.runGtt
import com.m5dev.gttdroid.native.withNativeOp
import java.io.File
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

data class TrackRow(
    val info: TrackInfo,
    val probe: AudioProbe?,
    val state: TrackState,
)

/** Everything the success card needs; the strings are resolved by the UI. */
data class ApplySuccess(
    val stationCode: String,
    val installed: Boolean,
    val replaced: Int,
    val entries: Int,
    val bytes: Long,
    /** Where the archive landed, shown as proof on the card. */
    val path: String? = null,
    /** What the replaced slots now play at, e.g. "32 kHz Mono". */
    val format: String? = null,
    /** The archive was reopened after install and its slots decode. */
    val verified: Boolean = false,
)

data class StudioUi(
    val sourcePath: String = "",
    val tracks: List<TrackRow> = emptyList(),
    val warnings: List<String> = emptyList(),
    val stationCode: String = DEFAULT_STATION_CODE,
    val installedStations: Set<String> = emptySet(),
    val busy: Boolean = false,
    val stage: RadioInstaller.Stage? = null,
    val progress: Float? = null,
    val message: String? = null,
    val error: String? = null,
    val errorKey: RadioInstaller.Failure? = null,
    /** Why, in one line, when the failure came from the native layer. */
    val errorReason: String? = null,
    val success: ApplySuccess? = null,
    val needsGameAccess: Boolean = false,
    val space: SpacePlan? = null,
    /** What the OS allows right now; null until the first refresh. */
    val access: StorageReport? = null,
    /** How the archive will be placed; null = nothing usable yet. */
    val mode: StorageMode? = null,
    /** Target/OS/permission/mkdirs/errno lines for the expandable details. */
    val diagnostics: String? = null,
    val outputPath: String? = null,
    val idxPath: String? = null,
    val outcome: PackOutcome? = null,
    val diff: RadioDiff? = null,
    val checking: Boolean = false,
    val pathReport: PathReport? = null,
    val pickerFallback: Boolean = false,
    /** How the rebuilt slots get their audio format; Auto follows the station. */
    val audioTarget: AudioTarget = AudioTarget.Auto,
    /** What the station's own slots play at, read from the archive. */
    val stationProfile: StationAudioProfile? = null,
    /** Paths of the tracks the user kept: only these reach the station. */
    val selected: Set<String> = emptySet(),
) {
    val trackBytes: Long get() = tracks.sumOf { it.info.size }

    val selectedRows: List<TrackRow> get() = tracks.filter { it.info.path in selected }

    val selectedBytes: Long get() = selectedRows.sumOf { it.info.size }

    val allSelected: Boolean get() = tracks.isNotEmpty() && selected.size == tracks.size

    /** The first readable track's format: what would play slow today. */
    val sourceFormat: AudioFormat?
        get() = tracks
            .firstOrNull { row -> row.probe?.let { it.hasFrame && it.sampleRate > 0 } == true }
            ?.probe
            ?.let { AudioFormat(it.sampleRate, it.channels) }

    /** The sentence above the install button, and what the estimate previews. */
    val audioMatch: AudioMatch
        get() = AudioMatch(audioTarget, stationProfile, sourceFormat)

    val cleanedCount: Int get() = tracks.count { it.state == TrackState.AUTO_CLEANED }
    val unreadableCount: Int get() = tracks.count { it.state == TrackState.UNREADABLE }
}

class RadioStudioViewModel(application: Application) : AndroidViewModel(application) {
    private val prefs = Prefs(application)
    private val installer = RadioInstaller(application, prefs)
    private val manifestFile = File(application.filesDir, "radio_manifest.txt")
    private val _ui = MutableStateFlow(
        StudioUi(
            stationCode = prefs.studioStation,
            audioTarget = AudioTarget.fromPrefs(prefs.audioTarget),
        ),
    )
    val ui: StateFlow<StudioUi> = _ui.asStateFlow()
    private var job: Job? = null

    init {
        val saved = prefs.studioFolder
        if (saved.isNotBlank()) {
            _ui.update { it.copy(sourcePath = saved) }
        }
    }

    fun cancel() {
        job?.cancel()
        _ui.update { it.copy(busy = false, stage = null, progress = null) }
    }

    /** Called when the screen opens; refreshes cheap, cached state only. */
    fun onOpen() {
        if (_ui.value.sourcePath.isBlank()) {
            val saved = prefs.studioFolder
            if (saved.isNotBlank()) {
                _ui.update { it.copy(sourcePath = saved) }
            }
        }
        val station = stationOrDefault(_ui.value.stationCode)
        _ui.update {
            it.copy(
                stationCode = station.code,
                installedStations = installedStations(),
            )
        }
        /* Drop our own stale scratch files before reporting free space. */
        job = viewModelScope.launch {
            installer.cleanStaleTemp()
            probeAccess()
            refreshProfile()
            val plan = currentSpace(_ui.value)
            _ui.update { it.copy(space = plan) }
        }
        if (_ui.value.sourcePath.isNotBlank()) {
            detectChanges()
        }
    }

    fun selectStation(code: String) {
        if (stationByCode(code) == null) return
        prefs.studioStation = code
        _ui.update { it.copy(stationCode = code, stationProfile = null) }
        job = viewModelScope.launch {
            refreshProfile()
            val plan = currentSpace(_ui.value)
            _ui.update { it.copy(space = plan) }
        }
    }

    /**
     * Picks the audio format the rebuilt slots will play at. [AudioTarget.Auto]
     * follows the station, which is the only setting that cannot go wrong.
     */
    fun setAudioTarget(target: AudioTarget) {
        if (target == _ui.value.audioTarget) return
        prefs.audioTarget = AudioTarget.toPrefs(target)
        _ui.update { it.copy(audioTarget = target) }
        job = viewModelScope.launch {
            if (target == AudioTarget.Auto) refreshProfile()
            val plan = currentSpace(_ui.value)
            _ui.update { it.copy(space = plan) }
        }
    }

    fun toggleTrack(path: String) {
        val state = _ui.value
        val next = if (path in state.selected) state.selected - path else state.selected + path
        _ui.update { it.copy(selected = next) }
        refreshSpace()
    }

    fun selectAllTracks() {
        _ui.update { it.copy(selected = it.tracks.map { row -> row.info.path }.toSet()) }
        refreshSpace()
    }

    fun selectNoneTracks() {
        _ui.update { it.copy(selected = emptySet()) }
        refreshSpace()
    }

    private fun refreshSpace() {
        job = viewModelScope.launch {
            val plan = currentSpace(_ui.value)
            _ui.update { it.copy(space = plan) }
        }
    }

    /**
     * The directory handed to gtt-core: the folder itself when everything is
     * kept, otherwise a staging folder of links to the chosen files. Links
     * cost no space, which matters on a 32 GB phone, and gtt-core follows them.
     */
    private suspend fun tracksDirFor(state: StudioUi): String? = withContext(Dispatchers.IO) {
        if (state.selected.isEmpty()) return@withContext null
        if (state.allSelected) return@withContext state.sourcePath
        val staging = File(getApplication<Application>().cacheDir, "selection/${state.stationCode}")
        staging.deleteRecursively()
        if (!staging.mkdirs()) return@withContext null
        val seen = mutableMapOf<String, Int>()
        state.selectedRows.forEach { row ->
            val base = row.info.name
            val index = (seen[base] ?: 0) + 1
            seen[base] = index
            val name = if (index == 1) base else "${index}_$base"
            val target = File(staging, name)
            val ok = runCatching { Os.symlink(row.info.path, target.absolutePath) }.isSuccess ||
                runCatching { Os.link(row.info.path, target.absolutePath) }.isSuccess ||
                runCatching { File(row.info.path).copyTo(target, overwrite = true) }.isSuccess
            if (!ok) return@withContext null
        }
        staging.absolutePath
    }

    /** Reads the slot format out of the station; silent when unavailable. */
    private suspend fun refreshProfile() {
        val state = _ui.value
        val profile = installer.stationProfile(
            state.stationCode,
            prefs.obbUri?.let { Uri.parse(it) },
        )
        _ui.update { it.copy(stationProfile = profile) }
    }

    fun clearSuccess() {
        _ui.update { it.copy(success = null) }
    }

    /** Remembers the SAF tree picked for the game's `files` directory. */
    fun setGameTree(uri: Uri) {
        SafFiles.takePersistable(getApplication(), uri, write = true)
        prefs.gameFilesUri = uri.toString()
        _ui.update {
            it.copy(
                needsGameAccess = false,
                message = getApplication<Application>().getString(R.string.game_folder_granted),
            )
        }
        job = viewModelScope.launch {
            val plan = currentSpace(_ui.value)
            _ui.update { it.copy(space = plan) }
        }
    }

    private fun installedStations(): Set<String> = GTA_STATIONS
        .map { it.code }
        .filterTo(mutableSetOf()) { installer.isInstalled(it) }

    /**
     * Free space against what the install will really write. The size comes
     * from gtt-core (unique tracks are stored once), so a 53 MB compilation
     * reads as ~53 MB and not slots x 53 MB.
     */
    private suspend fun currentSpace(state: StudioUi): SpacePlan {
        val target = installer.streamsDir() ?: getApplication<Application>().cacheDir
        val free = Storage.freeBytes(target.absolutePath)
        val tracksDir = tracksDirFor(state)
        val estimate = if (tracksDir == null) {
            null
        } else {
            installer.estimate(
                state.stationCode,
                tracksDir,
                prefs.obbUri?.let { Uri.parse(it) },
                state.audioTarget,
            )
        }
        val needed = estimate?.totalBytes ?: state.selectedBytes
        val backup = installer.backupBytes(state.stationCode)
        return spacePlan(needed, free, backup)
    }

    /** Manifest-only diff: no audio probing, no packing. */
    fun detectChanges() {
        val path = _ui.value.sourcePath
        if (path.isBlank()) return
        job = viewModelScope.launch {
            _ui.update { it.copy(checking = true) }
            val diff = detectInternal(path)
            _ui.update { it.copy(checking = false, diff = diff, error = diff?.error ?: it.error) }
        }
    }

    private suspend fun detectInternal(
        path: String,
        writeManifest: Boolean = false,
    ): RadioDiff? {
        val result = withContext(Dispatchers.IO) {
            runGtt {
                RadioDiff.parse(
                    GttNative.radioRescan(path, manifestFile.absolutePath, true, writeManifest),
                )
            }
        }
        return (result as? GttResult.Ok)?.value
    }

    fun importTree(uri: Uri) {
        job = viewModelScope.launch {
            _ui.update {
                it.copy(busy = true, error = null, message = null, pickerFallback = false)
            }
            val destination = File(
                getApplication<Application>().cacheDir,
                "studio/${System.currentTimeMillis()}",
            )
            val copy = withContext(Dispatchers.IO) {
                SafFiles.copyTree(getApplication(), uri, destination)
            }
            if (copy.files.isEmpty()) {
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

    /**
     * "Pick MP3 files": the user chose individual documents instead of a
     * folder. They are copied into the same staging folder a SAF tree uses, so
     * the rest of the pipeline (checkboxes, conversion, install) is unchanged.
     */
    fun importFiles(uris: List<Uri>) {
        if (uris.isEmpty()) return
        job = viewModelScope.launch {
            _ui.update {
                it.copy(busy = true, error = null, message = null, pickerFallback = false)
            }
            val destination = File(
                getApplication<Application>().cacheDir,
                "studio/${System.currentTimeMillis()}/picks",
            )
            val context = getApplication<Application>()
            val copied = withContext(Dispatchers.IO) {
                destination.mkdirs()
                uris.mapNotNull { uri ->
                    val name = SafFiles.displayName(context, uri)
                        ?.substringAfterLast('/')
                        ?.takeIf { it.isNotBlank() }
                        ?: "track-${System.currentTimeMillis()}.mp3"
                    val file = File(destination, name)
                    if (SafFiles.copyUriToFile(context, uri, file) > 0L) file else null
                }
            }
            if (copied.isEmpty()) {
                _ui.update {
                    it.copy(
                        busy = false,
                        pickerFallback = true,
                        error = context.getString(R.string.studio_pick_none),
                    )
                }
                return@launch
            }
            scanInternal(destination.absolutePath)
            if (copied.size < uris.size) {
                _ui.update {
                    it.copy(
                        message = context.getString(
                            R.string.studio_pick_skipped,
                            uris.size - copied.size,
                            uris.size,
                        ),
                    )
                }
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
        _ui.update {
            it.copy(
                busy = true,
                error = null,
                success = null,
                sourcePath = path,
                tracks = emptyList(),
            )
        }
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
                val plan = currentSpace(_ui.value.copy(tracks = rows))
                _ui.update {
                    it.copy(
                        busy = false,
                        tracks = rows,
                        selected = rows.map { row -> row.info.path }.toSet(),
                        warnings = parsed.warnings,
                        space = plan,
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
        return TrackRow(info, probe, trackState(probe))
    }

    /**
     * One tap: rebuild the vanilla station around the picked tracks and write
     * it into the game, keeping DJ / jingle slots untouched.
     */
    fun apply() {
        if (job?.isActive == true) return
        job = viewModelScope.launch {
            val state = _ui.value
            if (state.sourcePath.isBlank() || state.tracks.isEmpty()) {
                _ui.update { it.copy(error = "Pick a folder with audio files first") }
                return@launch
            }
            val tracksDir = tracksDirFor(state)
            if (tracksDir == null) {
                _ui.update {
                    it.copy(
                        busy = false,
                        error = getApplication<Application>()
                            .getString(R.string.studio_need_track),
                    )
                }
                return@launch
            }
            val station = stationOrDefault(state.stationCode)
            val access = state.access ?: run {
                probeAccess()
                _ui.value.access
            }
            val mode = state.mode ?: access?.preferred
            if (mode == null) {
                /* Nothing can write yet: show the grant card, not a stacktrace. */
                _ui.update {
                    it.copy(
                        busy = false,
                        stage = null,
                        error = null,
                        errorKey = if (access?.needsRuntimePermission == true) {
                            RadioInstaller.Failure.PERMISSION
                        } else {
                            RadioInstaller.Failure.BLOCKED
                        },
                        diagnostics = access?.details(),
                    )
                }
                return@launch
            }
            val space = currentSpace(state)
            _ui.update { it.copy(space = space) }
            if (!space.ok) {
                /* Nothing is written: the estimate is exact, so this is a
                 * plain "needs X, has Y" answer, not a failed install. */
                _ui.update {
                    it.copy(
                        busy = false,
                        stage = null,
                        errorKey = RadioInstaller.Failure.NO_SPACE,
                        error = null,
                        space = space,
                    )
                }
                return@launch
            }
            _ui.update {
                it.copy(
                    busy = true,
                    error = null,
                    errorKey = null,
                    errorReason = null,
                    message = null,
                    success = null,
                    stage = RadioInstaller.Stage.EXTRACTING,
                    progress = 0f,
                    space = space,
                    mode = mode,
                    diagnostics = null,
                    needsGameAccess = false,
                )
            }
            try {
                val result = installer.apply(
                    code = station.code,
                    tracksDir = tracksDir,
                    obbUri = prefs.obbUri?.let { Uri.parse(it) },
                    mode = mode,
                    target = state.audioTarget,
                    onStage = { stage -> _ui.update { it.copy(stage = stage) } },
                    onProgress = { done, total ->
                        _ui.update { it.copy(progress = progressFraction(done, total)) }
                    },
                )
                val plan = currentSpace(_ui.value)
                _ui.update {
                    it.copy(
                        busy = false,
                        stage = null,
                        progress = 1f,
                        success = ApplySuccess(
                            stationCode = station.code,
                            installed = true,
                            replaced = result.replaced,
                            entries = result.entries,
                            bytes = result.bytes,
                            path = _ui.value.outputPath
                                ?: installer.streamsDir()?.resolve("${station.code}.osw")?.path,
                            format = _ui.value.audioMatch.targetFormat.label,
                            verified = true,
                        ),
                        installedStations = installedStations(),
                        warnings = result.warnings,
                        needsGameAccess = false,
                        space = plan,
                    )
                }
            } catch (error: RadioInstaller.InstallException) {
                val plan = if (error.failure == RadioInstaller.Failure.NO_SPACE) {
                    val current = _ui.value.space
                    SpacePlan(
                        neededBytes = if (error.neededBytes > 0) error.neededBytes
                        else current?.neededBytes ?: 0L,
                        freeBytes = if (error.freeBytes > 0) error.freeBytes
                        else current?.freeBytes ?: 0L,
                        ok = false,
                        tight = false,
                    )
                } else {
                    _ui.value.space
                }
                probeAccess()
                _ui.update {
                    it.copy(
                        busy = false,
                        stage = null,
                        progress = null,
                        error = null,
                        errorKey = error.failure,
                        errorReason = error.reason,
                        diagnostics = error.diagnostics ?: it.access?.details(),
                        needsGameAccess = error.failure == RadioInstaller.Failure.WRITE_FAILED ||
                            error.failure == RadioInstaller.Failure.BLOCKED ||
                            error.failure == RadioInstaller.Failure.PERMISSION ||
                            error.failure == RadioInstaller.Failure.SHIZUKU,
                        space = plan,
                    )
                }
            } catch (error: Throwable) {
                _ui.update {
                    it.copy(
                        busy = false,
                        stage = null,
                        progress = null,
                        error = error.message ?: error.toString(),
                    )
                }
            } finally {
                sweepScratch()
            }
        }
    }

    /* Resume, a binder event and a permission result arrive as a burst; each
     * probe spawns `sh -c true` when Shizuku is authorized. One per burst. */
    private val accessRefresher = RefreshDebouncer(viewModelScope) { probeAccess() }

    /**
     * Re-reads permission/legacy/Shizuku/SAF state and picks a mode. Debounced,
     * and always on Dispatchers.IO: nothing here may touch the main thread.
     */
    fun refreshAccess() {
        accessRefresher.request()
    }

    /** Explicit "Refresh" tap: immediate, and the cached shell answer is dropped. */
    fun refreshAccessNow() {
        ShizukuSupport.resetProbe()
        accessRefresher.requestNow()
    }

    private suspend fun probeAccess() {
        val report = withContext(Dispatchers.IO) {
            StorageAccess.report(
                getApplication(),
                prefs.gameFilesUri?.let(Uri::parse),
                prefs.storagePermissionAsked,
            )
        }
        val stored = prefs.storageMode?.let { name ->
            runCatching { StorageMode.valueOf(name.uppercase()) }.getOrNull()
        }
        val mode = when {
            stored == StorageMode.DIRECT && !report.write.ok -> report.preferred
            stored != null -> stored
            else -> report.preferred
        }
        _ui.update { it.copy(access = report, mode = mode) }
    }

    /** Remembers the user's choice between direct, Shizuku and SAF. */
    fun chooseMode(mode: StorageMode) {
        prefs.storageMode = mode.name
        _ui.update {
            it.copy(mode = mode, errorKey = null, errorReason = null, diagnostics = null)
        }
    }

    /** Call right before launching the runtime permission dialog. */
    fun markPermissionAsked() {
        prefs.storagePermissionAsked = true
    }

    fun requestShizukuPermission() {
        ShizukuSupport.requestPermission()
    }

    fun openShizukuInstall() {
        ShizukuSupport.openInstallPage(getApplication())
    }

    fun openShizukuApp() {
        val context = getApplication<Application>()
        val intent = context.packageManager.getLaunchIntentForPackage(ShizukuSupport.PACKAGE)
        if (intent == null) {
            ShizukuSupport.openInstallPage(context)
            return
        }
        intent.addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK)
        runCatching { context.startActivity(intent) }
    }

    fun openAppSettings() {
        StorageAccess.openAppSettings(getApplication())
        _ui.update {
            it.copy(
                errorKey = null,
                errorReason = null,
                message = getApplication<Application>().getString(R.string.access_settings_hint),
            )
        }
    }

    fun clearError() {
        _ui.update {
            it.copy(errorKey = null, errorReason = null, error = null, diagnostics = null)
        }
    }

    /** Removes the override (or puts the backed-up original back). */
    fun restore() {
        if (job?.isActive == true) return
        job = viewModelScope.launch {
            val code = stationOrDefault(_ui.value.stationCode).code
            _ui.update { it.copy(busy = true, error = null, success = null) }
            val ok = installer.restore(code, prefs.obbUri?.let { Uri.parse(it) })
            _ui.update {
                it.copy(
                    busy = false,
                    installedStations = installedStations(),
                    message = if (ok) {
                        getApplication<Application>().getString(R.string.restore_done)
                    } else {
                        null
                    },
                    error = if (ok) {
                        null
                    } else {
                        getApplication<Application>().getString(R.string.restore_failed)
                    },
                )
            }
            sweepScratch()
        }
    }

    /** Advanced: writes a plain archive into the app folder for manual use. */
    fun pack() {
        if (job?.isActive == true) return
        job = viewModelScope.launch {
            try {
                packInternal()
            } finally {
                sweepScratch()
            }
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
        val base = stationOrDefault(state.stationCode).code
        val oswFile = File(outputDir, "$base.osw")
        val idxFile = File(outputDir, "$base.osw.idx")

        val space = currentSpace(state)
        if (!space.ok) {
            _ui.update { it.copy(busy = false, progress = null, error = "Not enough free space") }
            return false
        }

        /* No `.bak`: the pack output is scratch and can be rebuilt from the
         * picks, so a second 60 MB copy is pure waste. A failed pack deletes
         * its own partial file instead. */
        oswFile.delete()
        idxFile.delete()

        val listener = ProgressListener { done, total ->
            _ui.update { it.copy(progress = progressFraction(done, total)) }
        }
        val result = runGtt {
            withNativeOp { op ->
                openRw(oswFile).use { oswPfd ->
                    openRw(idxFile).use { idxPfd ->
                        PackOutcome.parse(
                            GttNative.oswPackDir(state.sourcePath, oswPfd.fd, idxPfd.fd, op, listener),
                        )
                    }
                }
            }
        }
        return when (result) {
            is GttResult.Err -> {
                oswFile.delete()
                idxFile.delete()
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
                val synced = detectInternal(state.sourcePath, writeManifest = true)
                _ui.update {
                    it.copy(
                        busy = false,
                        progress = 1f,
                        outputPath = oswFile.absolutePath,
                        idxPath = idxFile.absolutePath,
                        outcome = result.value,
                        warnings = result.value.warnings,
                        diff = synced,
                    )
                }
                true
            }
        }
    }

    /**
     * Deletes GTTDroid's scratch when the job ends, however it ends: success,
     * failure or cancellation. `NonCancellable` matters, or a cancelled
     * install leaves its 60 MB archive behind.
     */
    private suspend fun sweepScratch() {
        withContext(NonCancellable + Dispatchers.IO) {
            Scratch.sweep(getApplication())
        }
    }

    private fun openRw(file: File): ParcelFileDescriptor = ParcelFileDescriptor.open(
        file,
        ParcelFileDescriptor.MODE_CREATE or
            ParcelFileDescriptor.MODE_READ_WRITE or
            ParcelFileDescriptor.MODE_TRUNCATE,
    )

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
