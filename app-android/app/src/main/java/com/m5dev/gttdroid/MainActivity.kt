/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import android.Manifest
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.Surface
import androidx.compose.ui.Modifier
import com.m5dev.gttdroid.ui.GttApp
import com.m5dev.gttdroid.ui.theme.GttTheme
import com.m5dev.gttdroid.data.StorageAccess
import com.m5dev.gttdroid.data.Prefs

class MainActivity : ComponentActivity() {
    private val storagePermissions = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions(),
    ) { /* A denial is handled by the storage access card, never by a crash. */ }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        requestStorageIfNeeded()
        setContent {
            GttTheme {
                Surface(Modifier.fillMaxSize()) {
                    GttApp()
                }
            }
        }
    }

    /**
     * Android 10 and below: ask once for the legacy storage pair. On API 29
     * this grant is the only thing that lets a plain path write into
     * `Android/data`; without it the install card explains how to grant it.
     */
    private fun requestStorageIfNeeded() {
        if (Build.VERSION.SDK_INT > Build.VERSION_CODES.Q) return
        if (StorageAccess.hasPermission(this, StorageAccess.WRITE)) return
        Prefs(this).storagePermissionAsked = true
        storagePermissions.launch(
            arrayOf(
                Manifest.permission.READ_EXTERNAL_STORAGE,
                Manifest.permission.WRITE_EXTERNAL_STORAGE,
            ),
        )
    }
}
