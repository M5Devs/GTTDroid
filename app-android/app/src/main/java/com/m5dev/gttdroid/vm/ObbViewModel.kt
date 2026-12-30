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
import com.m5dev.gttdroid.data.SafFiles
import com.m5dev.gttdroid.domain.ZipEntryInfo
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

data class ObbUi(
    val label: String? = null,
    val entries: List<ZipEntryInfo> = emptyList(),
    val busy: Boolean = false,
    val progress: Float? = null,
    val message: String? = null,
    val error: String? = null,
    val selected: String? = null,
)

class ObbViewModel(application: Application) : AndroidViewModel(application) {
    private val prefs = Prefs(application)
    private val _ui = MutableStateFlow(ObbUi())
    val ui: StateFlow<ObbUi> = _ui.asStateFlow()

    private var archive: ParcelFileDescriptor? = null
    private var job: Job? = null

    fun cancel() {
        job?.cancel()
    }

    fun select(entry: String?) {
        _ui.update { it.copy(selected = entry) }
    }

    /** Called by the UI when a picker could not be launched at all. */
    fun pickerFailed(message: String) {
        _ui.update { it.copy(error = message) }
    }

    fun open(uri: Uri) {
        closeArchive()
        job = viewModelScope.launch {
            val context = getApplication<Application>()
            _ui.update { it.copy(busy = true, error = null, message = null) }
            /* Provider calls are binder round trips: keep them off the main thread. */
            val descriptor = withContext(Dispatchers.IO) {
                val resolver = context.contentResolver
                runCatching {
                    resolver.openFileDescriptor(uri, "rw") ?: resolver.openFileDescriptor(uri, "r")
                }.getOrNull()
            }
            if (descriptor == null) {
                _ui.update { it.copy(busy = false, error = "Cannot open the selected archive") }
                return@launch
            }
            val label = withContext(Dispatchers.IO) { SafFiles.displayName(context, uri) }
            archive = descriptor
            prefs.obbUri = uri.toString()
            _ui.update { it.copy(label = label, busy = false) }
            refresh()
        }
    }

    fun refresh() {
        val descriptor = archive ?: return
        job = viewModelScope.launch {
            _ui.update { it.copy(busy = true, error = null) }
            val result = withContext(Dispatchers.IO) {
                runGtt {
                    withNativeOp { op ->
                        GttNative.zipList(descriptor.fd, op)
                            .mapNotNull { ZipEntryInfo.fromRow(it) }
                    }
                }
            }
            _ui.update {
                when (result) {
                    is GttResult.Err -> it.copy(
                        busy = false,
                        error = "${result.error.name}: ${result.error.message}",
                    )
                    is GttResult.Ok -> it.copy(
                        busy = false,
                        entries = result.value,
                        message = "${result.value.size} entries",
                    )
                }
            }
        }
    }

    fun replace(entry: String, sourceUri: Uri) {
        val descriptor = archive ?: return
        job = viewModelScope.launch {
            _ui.update { it.copy(busy = true, progress = 0f, error = null, message = null) }
            val resolver = getApplication<Application>().contentResolver
            val source = runCatching { resolver.openFileDescriptor(sourceUri, "r") }.getOrNull()
            if (source == null) {
                _ui.update { it.copy(busy = false, error = "Cannot read the replacement file") }
                return@launch
            }
            val size = source.statSize.takeIf { it > 0 } ?: SafFiles.size(getApplication(), sourceUri)
            val listener = ProgressListener { done, total ->
                _ui.update { it.copy(progress = progressFraction(done, total)) }
            }
            val result = runGtt {
                withNativeOp { op ->
                    GttNative.zipReplace(descriptor.fd, entry, source.fd, size, op, listener)
                }
            }
            source.close()
            _ui.update {
                when (result) {
                    is GttResult.Err -> it.copy(
                        busy = false,
                        progress = null,
                        error = "${result.error.name}: ${result.error.message}",
                    )
                    is GttResult.Ok -> {
                        val values = result.value
                        val appended = values.getOrNull(0) == 1L
                        it.copy(
                            busy = false,
                            progress = 1f,
                            message = if (appended) {
                                "Replaced '$entry' (appended, archive grew to ${values.getOrNull(2)} bytes)"
                            } else {
                                "Replaced '$entry' in place (${values.getOrNull(1)} bytes)"
                            },
                        )
                    }
                }
            }
            refresh()
        }
    }

    fun extract(entry: String, outputUri: Uri) {
        val descriptor = archive ?: return
        job = viewModelScope.launch {
            _ui.update { it.copy(busy = true, progress = 0f, error = null, message = null) }
            val resolver = getApplication<Application>().contentResolver
            val output = runCatching { resolver.openFileDescriptor(outputUri, "rw") }.getOrNull()
            if (output == null) {
                _ui.update { it.copy(busy = false, error = "Cannot write the selected file") }
                return@launch
            }
            val listener = ProgressListener { done, total ->
                _ui.update { it.copy(progress = progressFraction(done, total)) }
            }
            val result = runGtt {
                withNativeOp { op ->
                    GttNative.zipExtract(descriptor.fd, entry, output.fd, op, listener)
                }
            }
            output.close()
            _ui.update {
                when (result) {
                    is GttResult.Err -> it.copy(
                        busy = false,
                        progress = null,
                        error = "${result.error.name}: ${result.error.message}",
                    )
                    is GttResult.Ok -> it.copy(
                        busy = false,
                        progress = 1f,
                        message = "Extracted $entry (${result.value} bytes)",
                    )
                }
            }
        }
    }

    fun compact(outputUri: Uri) {
        val descriptor = archive ?: return
        job = viewModelScope.launch {
            _ui.update { it.copy(busy = true, progress = 0f, error = null, message = null) }
            val resolver = getApplication<Application>().contentResolver
            val output = runCatching { resolver.openFileDescriptor(outputUri, "rw") }.getOrNull()
            if (output == null) {
                _ui.update { it.copy(busy = false, error = "Cannot write the selected file") }
                return@launch
            }
            val listener = ProgressListener { done, total ->
                _ui.update { it.copy(progress = progressFraction(done, total)) }
            }
            val result = runGtt {
                withNativeOp { op ->
                    GttNative.zipCompact(descriptor.fd, output.fd, op, listener)
                }
            }
            output.close()
            _ui.update {
                when (result) {
                    is GttResult.Err -> it.copy(
                        busy = false,
                        progress = null,
                        error = "${result.error.name}: ${result.error.message}",
                    )
                    is GttResult.Ok -> it.copy(
                        busy = false,
                        progress = 1f,
                        message = "Compacted: reclaimed ${result.value.getOrNull(0)} bytes " +
                            "(${result.value.getOrNull(1)} bytes output)",
                    )
                }
            }
        }
    }

    private fun closeArchive() {
        runCatching { archive?.close() }
        archive = null
    }

    override fun onCleared() {
        closeArchive()
        super.onCleared()
    }
}
