/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

/**
 * How a revert gets the original station back. The chosen value is written to
 * `station_backup/<code>/state.txt` and read again on "Restore original".
 *
 * [OBB] and [APK] are the interesting ones: the original ships inside the
 * game's own archive — the OBB, or the APK itself in an AIO build — so the
 * marker alone is enough and the 60 MB copy is deleted instead of parked in
 * `files/`. On a 32 GB phone with 1.4 GB free that copy was a quarter of the
 * free space. [COPY] means neither archive could be read at install time, so
 * the copy had to be kept; [CREATED] means the station did not exist before
 * and a revert simply deletes ours.
 */
internal object Revert {
    const val OBB = "obb"
    const val APK = "apk"
    const val COPY = "backup"
    const val CREATED = "created"

    fun marker(hadOriginal: Boolean, fromObb: Boolean, fromApk: Boolean = false): String = when {
        !hadOriginal -> CREATED
        fromObb -> OBB
        fromApk -> APK
        else -> COPY
    }
}
