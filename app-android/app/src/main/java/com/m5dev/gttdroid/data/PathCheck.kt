/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import java.io.File
import java.util.Locale

data class PathReport(
    val path: String,
    val exists: Boolean,
    val isDirectory: Boolean,
    val readable: Boolean,
    val audioFiles: Int,
    val message: String,
)

/**
 * Direct-path fallback for devices whose file picker cannot hand over a usable
 * document tree: checks that the game (and the app) can read the folder.
 */
object PathCheck {
    private val audioExtensions = listOf("mp3", "wav", "ogg")

    fun inspect(path: String, recursive: Boolean = true): PathReport {
        val trimmed = path.trim()
        if (trimmed.isEmpty()) {
            return PathReport(trimmed, false, false, false, 0, "empty path")
        }
        val dir = File(trimmed)
        val exists = dir.exists()
        val isDirectory = dir.isDirectory
        val readable = exists && isDirectory && dir.canRead()
        val audioFiles = if (readable) countAudio(dir, recursive) else 0
        val message = when {
            !exists -> "path not found"
            !isDirectory -> "not a folder"
            !readable -> "folder is not readable"
            audioFiles == 0 -> "no audio files here"
            else -> "$audioFiles audio files"
        }
        return PathReport(trimmed, exists, isDirectory, readable, audioFiles, message)
    }

    private fun countAudio(dir: File, recursive: Boolean): Int {
        val children = try {
            dir.listFiles()
        } catch (e: Throwable) {
            return 0
        } ?: return 0
        var total = 0
        for (child in children) {
            if (child.isDirectory) {
                if (recursive) total += countAudio(child, true)
            } else if (isAudio(child.name)) {
                total++
            }
        }
        return total
    }

    fun isAudio(name: String): Boolean =
        name.substringAfterLast('.', "").lowercase(Locale.US) in audioExtensions

    /** Common folders to offer when SAF cannot be used. */
    fun quickPicks(): List<String> = listOf(
        "/sdcard/Music",
        "/storage/emulated/0/Music",
        "/sdcard/Download",
    )
}
