/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.Context

class Prefs(context: Context) {
    private val store = context.getSharedPreferences("gttdroid", Context.MODE_PRIVATE)

    var radioFolder: String
        get() = store.getString("radio_folder", "") ?: ""
        set(value) = store.edit().putString("radio_folder", value).apply()

    var obbUri: String?
        get() = store.getString("obb_uri", null)
        set(value) = store.edit().putString("obb_uri", value).apply()

    var studioFolder: String
        get() = store.getString("studio_folder", "") ?: ""
        set(value) = store.edit().putString("studio_folder", value).apply()

    /** Last station used in Radio Studio, so step 2 opens on it. */
    var studioStation: String
        get() = store.getString("studio_station", "MH") ?: "MH"
        set(value) = store.edit().putString("studio_station", value).apply()

    /**
     * SAF tree for `Android/data/<game>/files`, needed to install on Android
     * 11+ where that directory is not readable through a plain path.
     */
    var gameFilesUri: String?
        get() = store.getString("game_files_uri", null)
        set(value) = store.edit().putString("game_files_uri", value).apply()

    /**
     * How the station reaches `Android/data`: "direct", "shizuku" or "saf".
     * Null means "let StorageAccess pick", which is what most users want.
     */
    var storageMode: String?
        get() = store.getString("storage_mode", null)
        set(value) = store.edit().putString("storage_mode", value).apply()

    /**
     * Audio target for the rebuilt slots: "auto" (follow the station, the
     * default) or "fix:<rate>:<channels>". Written by [AudioTarget.toPrefs].
     */
    var audioTarget: String
        get() = store.getString("audio_target", "auto") ?: "auto"
        set(value) = store.edit().putString("audio_target", value).apply()

    /** True once the app has actually asked for the storage permission. */
    var storagePermissionAsked: Boolean
        get() = store.getBoolean("storage_permission_asked", false)
        set(value) = store.edit().putBoolean("storage_permission_asked", value).apply()

}
