/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.Context
import java.io.File

/**
 * Every byte GTTDroid writes that is not the installed station.
 *
 * A rebuilt station is 50-60 MB. On a 32 GB phone with 1.4 GB free, one
 * leftover copy is 4% of what is left, and the app used to keep several:
 * the SAF import tree, the selection links, `apply-*` archives, `*.osw.tmp`
 * next to the game, and the `.bak` copies under `GTTDroid/out`. All of it is scratch - the
 * original always ships inside the OBB and the user's music is never copied
 * by us. So it is deleted as soon as the operation that made it ends, and
 * whatever a crash left behind is swept on the next start.
 */
object Scratch {
    /**
     * Cache entries GTTDroid owns. `cacheDir` also holds other libraries'
     * data, so the list is explicit: never wipe the whole directory.
     */
    private val CACHE_NAMES = listOf(
        "apply-",
        "selection",
        "imports",
        "studio",
        "restore-",
        "station-",
        "convert",
    )

    /** Suffixes of the files staged next to the game's station. */
    private val STATION_TEMPS = listOf(".osw.tmp", ".osw.idx.tmp")

    fun isCacheEntry(name: String): Boolean = CACHE_NAMES.any { name.startsWith(it) }

    fun isStationTemp(name: String): Boolean = STATION_TEMPS.any { name.endsWith(it) }

    fun size(file: File): Long =
        if (file.isFile) {
            file.length()
        } else {
            file.walkBottomUp().filter { it.isFile }.sumOf { it.length() }
        }

    /**
     * Deletes cache scratch and the staging folder, and returns the bytes
     * reclaimed. Called from `Application.onCreate` and from the `finally` of
     * every Apply / Pack / Convert, so the app never holds two of anything.
     *
     * [keep] is the folder the current operation is reading from; it is left
     * alone, so a sweep in the middle of an install cannot pull the tracks
     * out from under the packer.
     */
    fun sweep(context: Context, keep: String? = null): Long {
        var freed = 0L
        context.cacheDir.listFiles()?.forEach { file ->
            val inUse = keep != null && keep.startsWith(file.absolutePath)
            if (!inUse && isCacheEntry(file.name)) {
                freed += size(file)
                file.deleteRecursively()
            }
        }
        File(context.filesDir, "station_stage").let { stage ->
            if (stage.exists()) {
                freed += size(stage)
                stage.deleteRecursively()
            }
        }
        return freed
    }
}
