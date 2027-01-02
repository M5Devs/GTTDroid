/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

import java.util.Locale

/** Human readable byte count with binary units (1024 based). */
fun formatBytes(bytes: Long): String {
    if (bytes < 0) return "-"
    if (bytes < 1024) return "$bytes B"
    val units = listOf("KB", "MB", "GB", "TB")
    var value = bytes.toDouble() / 1024.0
    var unit = 0
    while (value >= 1024.0 && unit < units.lastIndex) {
        value /= 1024.0
        unit++
    }
    val pattern = if (value >= 100) "%.0f %s" else "%.1f %s"
    return String.format(Locale.US, pattern, value, units[unit])
}

/** 0..1 progress, 0 when total is unknown. */
fun progressFraction(done: Long, total: Long): Float {
    if (total <= 0) return 0f
    return (done.toDouble() / total.toDouble()).coerceIn(0.0, 1.0).toFloat()
}

/** Below 2 GB the storage card turns amber: packing and compacting need room. */
const val LOW_STORAGE_BYTES = 2L * 1024 * 1024 * 1024

fun isLowStorage(freeBytes: Long): Boolean = freeBytes in 1 until LOW_STORAGE_BYTES

/** True when [needed] bytes fit in [free] with a safety margin. */
fun hasEnoughSpace(free: Long, needed: Long, marginPercent: Int = 5): Boolean {
    if (needed <= 0) return true
    val margin = needed / 100L * marginPercent
    return free > needed + margin
}

/**
 * Space shown right above the Apply button: what the install writes against
 * what the phone has left. [extraBytes] covers the one-time backup of a
 * pre-existing station file.
 */
data class SpacePlan(
    val neededBytes: Long,
    val freeBytes: Long,
    val ok: Boolean,
    val tight: Boolean,
)

fun spacePlan(
    trackBytes: Long,
    freeBytes: Long,
    extraBytes: Long = 0L,
): SpacePlan {
    val needed = (trackBytes + extraBytes).coerceAtLeast(0L)
    val ok = hasEnoughSpace(freeBytes, needed)
    val tight = ok && freeBytes < needed * 2
    return SpacePlan(needed, freeBytes, ok, tight)
}
