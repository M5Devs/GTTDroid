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
}
