/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.util.Log
import java.io.PrintWriter
import java.io.StringWriter
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.CopyOnWriteArrayList

/** One unexpected failure, shown as a copyable dialog. */
data class AppError(
    val title: String,
    val message: String,
    val details: String? = null,
    val at: Long = System.currentTimeMillis(),
) {
    fun asText(): String = buildString {
        appendLine("$title: $message")
        appendLine(SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date(at)))
        if (!details.isNullOrBlank()) {
            appendLine()
            appendLine(details)
        }
    }.trim()
}

/**
 * Process-wide error sink. Screens subscribe from composition, and the crash
 * handler writes the same text to files/crash_last.txt so a silent exit can
 * still be diagnosed on the next launch.
 */
object ErrorCenter {
    private const val TAG = "GTTDroid"
    private val listeners = CopyOnWriteArrayList<(AppError) -> Unit>()

    @Volatile
    private var last: AppError? = null

    fun addListener(listener: (AppError) -> Unit) {
        listeners += listener
        last?.let(listener)
    }

    fun removeListener(listener: (AppError) -> Unit) {
        listeners -= listener
    }

    fun report(title: String, message: String, details: String? = null) {
        val error = AppError(title, message, details)
        last = error
        Log.e(TAG, error.asText())
        listeners.forEach { runCatching { it(error) } }
    }

    fun report(title: String, throwable: Throwable) {
        report(title, describe(throwable), stackTrace(throwable))
    }

    /** Non-fatal note: logged only, never shown as a dialog. */
    fun log(title: String, message: String) {
        Log.w(TAG, "$title: $message")
    }

    fun describe(throwable: Throwable): String =
        "${throwable.javaClass.simpleName}: ${throwable.message ?: "no message"}"

    fun stackTrace(throwable: Throwable): String =
        StringWriter().also { throwable.printStackTrace(PrintWriter(it)) }.toString()
}
