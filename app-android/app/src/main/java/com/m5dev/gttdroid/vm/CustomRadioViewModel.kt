/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.vm

import android.app.Application
import android.net.Uri
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.m5dev.gttdroid.data.ErrorCenter
import com.m5dev.gttdroid.data.GameApk
import com.m5dev.gttdroid.data.GamePaths
import com.m5dev.gttdroid.data.Scratch
import com.m5dev.gttdroid.data.Prefs
import com.m5dev.gttdroid.data.PathCheck
import com.m5dev.gttdroid.data.PathReport
import com.m5dev.gttdroid.data.SafFiles
import com.m5dev.gttdroid.data.ShizukuState
import com.m5dev.gttdroid.data.ShizukuSupport
import com.m5dev.gttdroid.domain.RadioConfig
import com.m5dev.gttdroid.native.GttNative
import com.m5dev.gttdroid.native.GttResult
import com.m5dev.gttdroid.native.runGtt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File

data class CustomRadioUi(
    val config: RadioConfig = RadioConfig.DEFAULTS,
    val iniPath: String = "",
    val busy: Boolean = false,
    val message: String? = null,
    val error: String? = null,
    val modsDir: String? = null,
    val pluginInstalled: Boolean = false,
    val dataDir: String? = null,
    val pathReport: PathReport? = null,
    val pickerFallback: Boolean = false,
)

class CustomRadioViewModel(application: Application) : AndroidViewModel(application) {
    private val prefs = Prefs(application)
    private val _ui = MutableStateFlow(CustomRadioUi())
    val ui: StateFlow<CustomRadioUi> = _ui.asStateFlow()

    val iniFile: File = File(application.filesDir, "gtt_radio.ini")

    init {
        load()
    }

    fun load() {
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null) }
            val context = getApplication<Application>()
            val result = withContext(Dispatchers.IO) {
                runGtt { RadioConfig.fromPairs(GttNative.radioReadConfig(iniFile.absolutePath)) }
            }
            /* The APK matters here too: an AIO install has no OBB to show. */
            val game = withContext(Dispatchers.IO) {
                GamePaths.detect(GameApk.install(context))
            }
            when (result) {
                is GttResult.Err -> _ui.update {
                    it.copy(busy = false, error = "${result.error.name}: ${result.error.message}")
                }
                is GttResult.Ok -> {
                    val config = result.value.copy(
                        folder = result.value.folder.ifBlank { prefs.radioFolder },
                    )
                    _ui.update {
                        it.copy(
                            busy = false,
                            config = config,
                            iniPath = iniFile.absolutePath,
                            modsDir = game.modsDir,
                            pluginInstalled = game.pluginInstalled,
                            dataDir = game.dataDir,
                        )
                    }
                }
            }
            // Make sure the file exists even when it was just created in memory.
            if (!iniFile.exists()) {
                withContext(Dispatchers.IO) {
                    runGtt {
                        GttNative.radioWriteConfig(
                            iniFile.absolutePath,
                            _ui.value.config.stationName,
                            _ui.value.config.folder,
                            _ui.value.config.icon,
                            _ui.value.config.volume,
                            _ui.value.config.shuffle,
                            _ui.value.config.playback,
                            _ui.value.config.mode,
                            _ui.value.config.enabled,
                            _ui.value.config.autostart,
                            _ui.value.config.recursive,
                        )
                    }
                }
            }
            (context as Application).let { }
        }
    }

    fun update(transform: (RadioConfig) -> RadioConfig) {
        _ui.update { it.copy(config = transform(it.config), error = null) }
    }

    private fun writeTo(path: String): GttResult<Unit> {
        val config = _ui.value.config
        return runGtt {
            GttNative.radioWriteConfig(
                path,
                config.stationName.trim().ifBlank { "GTT Radio" },
                config.folder.trim(),
                config.icon.trim(),
                config.volume.coerceIn(0, 100),
                config.shuffle,
                config.playback,
                config.mode,
                config.enabled,
                config.autostart,
                config.recursive,
            )
        }
    }

    fun save() {
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, message = null, error = null) }
            val result = withContext(Dispatchers.IO) { writeTo(iniFile.absolutePath) }
            if (result is GttResult.Ok) {
                prefs.radioFolder = _ui.value.config.folder
            }
            _ui.update {
                it.copy(
                    busy = false,
                    message = if (result is GttResult.Ok) "Saved gtt_radio.ini" else null,
                    error = (result as? GttResult.Err)?.let { err ->
                        "${err.error.name}: ${err.error.message}"
                    },
                )
            }
        }
    }

    /** Writes straight into the game mods folder when the OS allows it. */
    fun installToGame() {
        val mods = _ui.value.modsDir
        if (mods == null) {
            _ui.update { it.copy(error = "Game data folder not found") }
            return
        }
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null, message = null) }
            val target = File(mods, "gtt_radio.ini")
            val result = withContext(Dispatchers.IO) {
                if (!File(mods).canWrite()) {
                    null
                } else {
                    writeTo(target.absolutePath)
                }
            }
            _ui.update {
                when (result) {
                    null -> it.copy(
                        busy = false,
                        error = "Android/data is not writable here; use Shizuku or export the file",
                    )
                    is GttResult.Err -> it.copy(
                        busy = false,
                        error = "${result.error.name}: ${result.error.message}",
                    )
                    is GttResult.Ok -> it.copy(
                        busy = false,
                        message = "Installed to $mods",
                    )
                }
            }
        }
    }

    fun installWithShizuku() {
        val dataDir = _ui.value.dataDir
        if (dataDir == null) {
            _ui.update { it.copy(error = "Game data folder not found") }
            return
        }
        if (ShizukuSupport.state(getApplication()) != ShizukuState.READY) {
            _ui.update { it.copy(error = "Shizuku is not ready") }
            return
        }
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null) }
            val saved = withContext(Dispatchers.IO) { writeTo(iniFile.absolutePath) }
            if (saved is GttResult.Err) {
                _ui.update {
                    it.copy(busy = false, error = "${saved.error.name}: ${saved.error.message}")
                }
                return@launch
            }
            val target = "$dataDir/mods/gtt_radio.ini"
            /* Streamed from here: the shell runs as uid 2000 and cannot open
             * this app's cache to `cp` the file itself. */
            val result = withContext(Dispatchers.IO) {
                ShizukuSupport.writeFile(iniFile, target)
            }
            _ui.update {
                it.copy(
                    busy = false,
                    message = if (result.ok) "Installed with Shizuku: $target" else null,
                    error = if (result.ok) null else "Shizuku write failed: ${result.describe()}",
                )
            }
        }
    }

    fun exportTo(uri: Uri) {
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null) }
            val saved = withContext(Dispatchers.IO) { writeTo(iniFile.absolutePath) }
            if (saved is GttResult.Err) {
                _ui.update {
                    it.copy(busy = false, error = "${saved.error.name}: ${saved.error.message}")
                }
                return@launch
            }
            val ok = withContext(Dispatchers.IO) {
                SafFiles.copyFileToUri(getApplication(), iniFile, uri)
            }
            _ui.update {
                it.copy(
                    busy = false,
                    message = if (ok) "Exported gtt_radio.ini" else null,
                    error = if (ok) null else "Export failed",
                )
            }
        }
    }

    fun importFolder(uri: Uri) {
        viewModelScope.launch {
            try {
                importFolderInternal(uri)
            } finally {
                /* The SAF copy exists only to reach /sdcard/Music. */
                withContext(NonCancellable + Dispatchers.IO) {
                    Scratch.sweep(getApplication())
                }
            }
        }
    }

    /** Copies a SAF folder into a game-readable public path. */
    private suspend fun importFolderInternal(uri: Uri) {
        _ui.update { it.copy(busy = true, error = null, message = null, pickerFallback = false) }
        val context = getApplication<Application>()
        val name = SafFiles.displayName(context, uri).ifBlank { "RadioFolder" }
        val cache = File(context.cacheDir, "imports/$name")
        val copy = withContext(Dispatchers.IO) { SafFiles.copyTree(context, uri, cache) }
        if (copy.files.isEmpty()) {
            /* The provider did not hand over a usable tree: fall back to a
             * typed path instead of leaving the user with a silent failure. */
            _ui.update {
                it.copy(
                    busy = false,
                    pickerFallback = true,
                    error = copy.error ?: "No files could be read from that folder",
                )
            }
            return
        }
        val target = "/sdcard/Music/GTTDroid/$name"
        val ok = withContext(Dispatchers.IO) {
            when {
                File("/sdcard/Music").canWrite() -> copyDirectory(cache, File(target))
                ShizukuSupport.state(context) == ShizukuState.READY ->
                    ShizukuSupport.copyTree(cache, target).also { result ->
                        if (!result.ok) {
                            ErrorCenter.log("Custom radio", "copy ${cache.path}: ${result.describe()}")
                        }
                    }.ok
                else -> false
            }
        }
        _ui.update {
            if (ok) {
                it.copy(
                    busy = false,
                    config = it.config.copy(folder = target),
                    message = "Copied to $target",
                )
            } else {
                it.copy(
                    busy = false,
                    error = "Cannot write to /sdcard/Music on this Android version; " +
                        "type a folder path the game can read, or enable Shizuku",
                )
            }
        }
    }

    /** Direct-path fallback: validates the folder currently in the config. */
    fun validatePath(path: String = _ui.value.config.folder) {
        _ui.update { it.copy(pathReport = PathCheck.inspect(path), error = null) }
    }

    /** Adopts a typed or quick-picked folder as the station folder. */
    fun usePath(path: String) {
        val report = PathCheck.inspect(path)
        _ui.update {
            it.copy(
                config = it.config.copy(folder = path),
                pathReport = report,
                pickerFallback = false,
                error = if (report.audioFiles > 0) null else report.message,
            )
        }
    }

    /** Called by the UI when a picker could not be launched at all. */
    fun pickerFailed(message: String) {
        _ui.update { it.copy(pickerFallback = true, error = message) }
    }

    private fun copyDirectory(source: File, target: File): Boolean = runCatching {
        source.copyRecursively(target, overwrite = true)
        true
    }.getOrDefault(false)

    fun setIcon(uri: Uri) {
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null) }
            val name = withContext(Dispatchers.IO) {
                SafFiles.displayName(getApplication(), uri)
            }
            val extension = name.substringAfterLast('.', "png").take(5)
            val target = File(getApplication<Application>().filesDir, "radio_icon.$extension")
            val copied = withContext(Dispatchers.IO) {
                SafFiles.copyUriToFile(getApplication(), uri, target)
            }
            if (copied < 0) {
                _ui.update { it.copy(busy = false, error = "Cannot read the selected image") }
                return@launch
            }
            update { it.copy(icon = target.absolutePath) }
            _ui.update { it.copy(busy = false, message = "Icon updated") }
        }
    }
}
