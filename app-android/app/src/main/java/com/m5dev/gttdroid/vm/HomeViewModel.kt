/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.vm

import android.app.Application
import android.net.Uri
import android.os.Build
import android.util.Log
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.m5dev.gttdroid.data.GameApk
import com.m5dev.gttdroid.data.GamePaths
import com.m5dev.gttdroid.data.GameStatus
import com.m5dev.gttdroid.data.ShizukuEvent
import com.m5dev.gttdroid.data.ShizukuProbe
import com.m5dev.gttdroid.data.ShizukuState
import com.m5dev.gttdroid.data.ShizukuSupport
import com.m5dev.gttdroid.data.Storage
import com.m5dev.gttdroid.domain.RefreshDebouncer
import com.m5dev.gttdroid.native.GttNative
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

import kotlinx.coroutines.withContext
import com.m5dev.gttdroid.data.StorageAccess
import com.m5dev.gttdroid.data.StorageMode
import com.m5dev.gttdroid.data.StorageReport
import com.m5dev.gttdroid.data.Prefs
import com.m5dev.gttdroid.data.AccessAction

data class HomeUi(
    val version: String = "",
    val game: GameStatus? = null,
    val freeBytes: Long = -1,
    val totalBytes: Long = -1,
    val shizuku: ShizukuState = ShizukuState.NOT_NEEDED,
    val shizukuProbe: ShizukuProbe = ShizukuProbe(),
    val access: StorageReport? = null,
    val mode: StorageMode? = null,
    val loading: Boolean = true,
) {
    val accessAction: AccessAction get() = access?.action() ?: AccessAction.NONE
}

class HomeViewModel(application: Application) : AndroidViewModel(application) {
    private val prefs = Prefs(application)
    private val _ui = MutableStateFlow(HomeUi())
    val ui: StateFlow<HomeUi> = _ui.asStateFlow()

    /* A resume, a binder event and a permission result can all arrive within a
     * few hundred milliseconds; each used to cost a full probe plus a spawned
     * `sh -c true`, which is what made the screen feel sluggish once Shizuku
     * connected. One probe per burst, on Dispatchers.IO. */
    private val refresher = RefreshDebouncer(viewModelScope) { load() }

    init {
        /* The sticky listener fires now if the binder is already there, and on
         * every later grant/death, so the card never sits on a stale state
         * after the user starts Shizuku and comes back. */
        ShizukuSupport.startWatching { event -> onShizukuEvent(event) }
        refresh()
    }

    private fun onShizukuEvent(event: ShizukuEvent) {
        Log.i(TAG, "shizuku event $event -> refresh")
        /* The binder or the grant changed: the cached shell answer is stale. */
        ShizukuSupport.resetProbe()
        refresh()
    }

    override fun onCleared() {
        refresher.cancel()
        ShizukuSupport.stopWatching()
        super.onCleared()
    }

    /** Debounced refresh: coalesces resume + binder bursts into one probe. */
    fun refresh() {
        refresher.request()
    }

    /** Explicit "Refresh" tap: no wait, and the cached shell answer is dropped. */
    fun refreshNow() {
        ShizukuSupport.resetProbe()
        /* The game may have been installed or updated while we were away. */
        GameApk.invalidate()
        refresher.requestNow()
    }

    /** The whole dashboard, built off the main thread. */
    private suspend fun load() {
        _ui.update { it.copy(loading = true) }
        val snapshot = withContext(Dispatchers.IO) {
            val context = getApplication<Application>()
            val base = context.filesDir.absolutePath
            val apk = GameApk.install(context)
            val report = StorageAccess.report(
                context,
                prefs.gameFilesUri?.let { Uri.parse(it) },
                prefs.storagePermissionAsked,
            )
            HomeUi(
                version = runCatching { GttNative.version() }.getOrDefault(""),
                game = GamePaths.detect(apk),
                freeBytes = Storage.freeBytes(base),
                totalBytes = Storage.totalBytes(base),
                shizuku = ShizukuSupport.stateOf(report.shizukuProbe, Build.VERSION.SDK_INT),
                shizukuProbe = report.shizukuProbe,
                access = report,
                mode = report.preferred,
                loading = false,
            )
        }
        _ui.value = snapshot
    }

    fun markPermissionAsked() {
        prefs.storagePermissionAsked = true
    }

    fun openAppSettings() {
        StorageAccess.openAppSettings(getApplication())
    }

    fun requestShizukuPermission() {
        ShizukuSupport.requestPermission()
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

    private companion object {
        const val TAG = "GTTDroid/Shizuku"
    }

    fun openShizukuInstall() {
        ShizukuSupport.openInstallPage(getApplication())
    }

    fun openUrl(url: String) {
        ShizukuSupport.openUrl(getApplication(), url)
    }

    val androidSdk: Int get() = Build.VERSION.SDK_INT
}
