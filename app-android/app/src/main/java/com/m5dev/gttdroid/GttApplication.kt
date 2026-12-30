/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import android.app.Application
import android.os.Build
import com.m5dev.gttdroid.data.ErrorCenter
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Installs a last-resort handler: the details of a fatal error are written to
 * files/crash_last.txt before the system handler runs, and the next launch
 * shows them as a copyable dialog.
 */
class GttApplication : Application() {
    override fun onCreate() {
        super.onCreate()
        installCrashHandler()
    }

    private fun installCrashHandler() {
        val previous = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { thread, throwable ->
            runCatching { File(filesDir, CRASH_FILE).writeText(describeCrash(thread, throwable)) }
            previous?.uncaughtException(thread, throwable)
        }
    }

    private fun describeCrash(thread: Thread, throwable: Throwable): String = buildString {
        appendLine("GTTDroid crash report")
        appendLine("time: " + SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date()))
        appendLine("thread: " + thread.name)
        appendLine(
            "device: " + Build.MANUFACTURER + " " + Build.MODEL +
                " / Android " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")",
        )
        appendLine()
        append(ErrorCenter.stackTrace(throwable))
    }

    companion object {
        const val CRASH_FILE = "crash_last.txt"
    }
}
