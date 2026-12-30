/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.ActivityNotFoundException
import android.net.Uri
import android.provider.DocumentsContract
import androidx.activity.result.ActivityResultLauncher

/**
 * Launches a picker and turns the failure modes seen on Android 10 / ColorOS
 * into a message instead of a crash: no handling activity, a provider that
 * refuses the request, or a broken intent from an OEM file manager.
 */
fun <T> ActivityResultLauncher<T>.launchSafe(input: T, onFailure: (String) -> Unit) {
    try {
        launch(input)
    } catch (e: ActivityNotFoundException) {
        onFailure("No file picker is available on this device. Type the folder path instead.")
    } catch (e: SecurityException) {
        onFailure("The system file picker refused access: " + (e.message ?: "security error"))
    } catch (e: Throwable) {
        ErrorCenter.report("File picker", e)
        onFailure("Could not open the file picker: " + ErrorCenter.describe(e))
    }
}

/** ColorOS sometimes returns a plain document URI where a tree was requested. */
fun isUsableTree(uri: Uri): Boolean = try {
    DocumentsContract.isTreeUri(uri)
} catch (e: Throwable) {
    false
}

/** Short, log-friendly description of a provider URI. */
fun describeUri(uri: Uri): String = "${uri.scheme}://${uri.authority}"
