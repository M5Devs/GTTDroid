/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

import com.m5dev.gttdroid.data.GameArchive

/** One archive asked for the station, and what came back (null = unreadable). */
data class ApkAttempt(val archive: GameArchive, val hit: ObbStationHit?)

/** How a station found inside an archive can be read. */
enum class ApkPlan {
    /** STORE entry: read through a byte-range window, nothing is written. */
    STREAM,

    /** DEFLATE entry: inflate once into cache scratch, then read the file. */
    INFLATE,
}

/**
 * Which archive holds a station, plus a line per archive that did not, so a
 * failure can name the reason instead of the symptom.
 */
data class ApkChoice(
    val archive: GameArchive?,
    val entry: String?,
    val method: Int? = null,
    val notes: List<String>,
) {
    val found: Boolean get() = archive != null && entry != null

    val plan: ApkPlan?
        get() = when {
            !found -> null
            method == ApkStations.METHOD_STORE -> ApkPlan.STREAM
            method == ApkStations.METHOD_DEFLATE -> ApkPlan.INFLATE
            else -> null
        }
}

/**
 * Station lookup inside the installed APK(s).
 *
 * An AIO build keeps `assets/audio/streams/<CODE>.osw` in its own ZIP. gtt-core
 * finds those paths already (case-insensitive, any prefix directory, `<code>`
 * at the root). A STOREd entry is streamed through a byte-range window; an APK
 * built with default compression holds the assets as DEFLATE, which a window
 * cannot seek in — those are inflated once, in 64 KiB windows, into cache
 * scratch instead of being reported as missing.
 */
object ApkStations {
    const val METHOD_STORE = 0
    const val METHOD_DEFLATE = 8

    fun methodName(method: Int): String = when (method) {
        METHOD_STORE -> "STORE"
        METHOD_DEFLATE -> "DEFLATE"
        else -> "method=$method"
    }

    /** First usable hit wins; every miss leaves one readable note. */
    fun choose(attempts: List<ApkAttempt>): ApkChoice {
        val notes = mutableListOf<String>()
        for (attempt in attempts) {
            val archive = attempt.archive
            val hit = attempt.hit
            when {
                hit == null ->
                    notes += "${archive.name}: unreadable"
                !hit.found ->
                    notes += "${archive.name}: no ${hit.code} station (${hit.entries} entries)" +
                        if (hit.samples.isEmpty()) {
                            ""
                        } else {
                            "; .osw seen: " + hit.samples.take(5).joinToString(", ")
                        }
                hit.method == METHOD_STORE -> {
                    notes += "${archive.name}: ${hit.name} @ ${hit.offset} " +
                        "(${hit.size} bytes, STORE)"
                    return ApkChoice(archive, hit.name, hit.method, notes)
                }
                hit.method == METHOD_DEFLATE -> {
                    notes += "${archive.name}: ${hit.name} is DEFLATE " +
                        "(${hit.size} bytes packed), inflated to cache"
                    return ApkChoice(archive, hit.name, hit.method, notes)
                }
                else ->
                    notes += "${archive.name}: ${hit.name} uses ${methodName(hit.method)}"
            }
        }
        return ApkChoice(null, null, notes = notes)
    }
}
