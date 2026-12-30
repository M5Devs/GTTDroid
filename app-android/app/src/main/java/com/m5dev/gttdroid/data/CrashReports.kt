/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.Context
import com.m5dev.gttdroid.GttApplication
import java.io.File

/** Reads and clears the report written by [GttApplication]'s crash handler. */
object CrashReports {
    fun read(context: Context): String? = try {
        val file = File(context.filesDir, GttApplication.CRASH_FILE)
        if (file.exists()) file.readText().ifBlank { null } else null
    } catch (e: Throwable) {
        null
    }

    fun clear(context: Context) {
        runCatching { File(context.filesDir, GttApplication.CRASH_FILE).delete() }
    }
}
