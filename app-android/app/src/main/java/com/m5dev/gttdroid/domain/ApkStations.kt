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

/**
 * Which archive holds a streamable station, plus a line per archive that did
 * not, so a failure can name the reason instead of the symptom.
 */
data class ApkChoice(
    val archive: GameArchive?,
    val entry: String?,
    val notes: List<String>,
) {
    val found: Boolean get() = archive != null && entry != null
}

/**
 * Station lookup inside the installed APK(s).
 *
 * An AIO build keeps `assets/audio/streams/<CODE>.osw` in its own ZIP. gtt-core
 * finds those paths already (case-insensitive, any prefix directory, `<code>`
 * at the root) and streams them through a byte-range window — but only when
 * the entry is STOREd. An APK built with default compression holds assets as
 * DEFLATE, which cannot be windowed, so this reports "DEFLATE (method=8)"
 * rather than "not found".
 */
object ApkStations {
    const val METHOD_STORE = 0
    const val METHOD_DEFLATE = 8

    fun methodName(method: Int): String = when (method) {
        METHOD_STORE -> "STORE"
        METHOD_DEFLATE -> "DEFLATE"
        else -> "method=$method"
    }

    /** First STORE hit wins; every miss leaves one readable note. */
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
                hit.method != METHOD_STORE ->
                    notes += "${archive.name}: ${hit.name} is ${methodName(hit.method)}, " +
                        "only STORE entries can be streamed"
                else -> {
                    notes += "${archive.name}: ${hit.name} @ ${hit.offset} " +
                        "(${hit.size} bytes, STORE)"
                    return ApkChoice(archive, hit.name, notes)
                }
            }
        }
        return ApkChoice(null, null, notes)
    }
}
