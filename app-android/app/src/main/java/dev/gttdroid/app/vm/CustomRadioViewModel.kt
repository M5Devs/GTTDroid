/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package dev.gttdroid.app.vm

import android.app.Application
import android.net.Uri
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import dev.gttdroid.app.data.GamePaths
import dev.gttdroid.app.data.Prefs
import dev.gttdroid.app.data.SafFiles
import dev.gttdroid.app.data.ShizukuState
import dev.gttdroid.app.data.ShizukuSupport
import dev.gttdroid.app.domain.RadioConfig
import dev.gttdroid.app.native.GttNative
import dev.gttdroid.app.native.GttResult
import dev.gttdroid.app.native.runGtt
import kotlinx.coroutines.Dispatchers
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
            val game = withContext(Dispatchers.IO) { GamePaths.detect() }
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
            val ok = withContext(Dispatchers.IO) {
                ShizukuSupport.copyFile(iniFile.absolutePath, target)
            }
            _ui.update {
                it.copy(
                    busy = false,
                    message = if (ok) "Installed with Shizuku: $target" else null,
                    error = if (ok) null else "Shizuku copy failed",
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

    /** Copies a SAF folder into a game-readable public path. */
    fun importFolder(uri: Uri) {
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null, message = null) }
            val context = getApplication<Application>()
            val name = SafFiles.displayName(context, uri).ifBlank { "RadioFolder" }
            val cache = File(context.cacheDir, "imports/$name")
            val copied = withContext(Dispatchers.IO) { SafFiles.copyTreeToDir(context, uri, cache) }
            if (copied.isEmpty()) {
                _ui.update { it.copy(busy = false, error = "No files could be read from that folder") }
                return@launch
            }
            val target = "/sdcard/Music/GTTDroid/$name"
            val ok = withContext(Dispatchers.IO) {
                when {
                    File("/sdcard/Music").canWrite() -> copyDirectory(cache, File(target))
                    ShizukuSupport.state(context) == ShizukuState.READY ->
                        ShizukuSupport.copyDir(cache.absolutePath, target)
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
    }

    private fun copyDirectory(source: File, target: File): Boolean = runCatching {
        source.copyRecursively(target, overwrite = true)
        true
    }.getOrDefault(false)

    fun setIcon(uri: Uri) {
        viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null) }
            val name = SafFiles.displayName(getApplication(), uri)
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
