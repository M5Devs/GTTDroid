/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.os.StatFs
import java.io.File

object Storage {
    /** Available bytes on the filesystem holding [path], or -1. */
    fun freeBytes(path: String): Long = try {
        StatFs(path).availableBytes
    } catch (error: Throwable) {
        -1L
    }

    fun totalBytes(path: String): Long = try {
        StatFs(path).totalBytes
    } catch (error: Throwable) {
        -1L
    }

    /** Free space for a file: uses its parent directory. */
    fun freeBytesFor(file: File): Long {
        val parent = file.parentFile ?: file
        return freeBytes(parent.absolutePath)
    }
}
