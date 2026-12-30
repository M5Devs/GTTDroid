/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

/**
 * Exact size of the archive an install will write, computed by gtt-core from
 * the source station and the picked tracks. Because slots share one payload
 * per unique track this is about 1x the tracks, not slots x tracks.
 */
data class InstallEstimate(
    val oswBytes: Long,
    val idxBytes: Long,
    val replaced: Int,
    val entries: Int,
    val fits: Boolean,
) {
    val totalBytes: Long get() = oswBytes + idxBytes

    companion object {
        /** Parses `osw=|idx=|replaced=|entries=|fits=` from the JNI bridge. */
        fun parse(line: String): InstallEstimate? {
            val fields = line.split('|').mapNotNull { part ->
                val index = part.indexOf('=')
                if (index <= 0) null else part.substring(0, index) to part.substring(index + 1)
            }.toMap()
            val osw = fields["osw"]?.toLongOrNull() ?: return null
            val idx = fields["idx"]?.toLongOrNull() ?: return null
            return InstallEstimate(
                oswBytes = osw,
                idxBytes = idx,
                replaced = fields["replaced"]?.toIntOrNull() ?: 0,
                entries = fields["entries"]?.toIntOrNull() ?: 0,
                fits = fields["fits"] != "0",
            )
        }
    }
}

/** What `zipFindStation` saw inside the OBB. */
data class ObbStationHit(
    val found: Boolean,
    val name: String?,
    val offset: Long,
    val size: Long,
    val entries: Int,
    val samples: List<String>,
) {
    companion object {
        fun parse(lines: Array<String>): ObbStationHit {
            var found = false
            var name: String? = null
            var offset = 0L
            var size = 0L
            var entries = 0
            val samples = mutableListOf<String>()
            for (line in lines) {
                when {
                    line == "found=1" -> found = true
                    line.startsWith("name=") -> name = line.removePrefix("name=")
                    line.startsWith("offset=") ->
                        offset = line.removePrefix("offset=").toLongOrNull() ?: 0L
                    line.startsWith("size=") ->
                        size = line.removePrefix("size=").toLongOrNull() ?: 0L
                    line.startsWith("entries=") ->
                        entries = line.removePrefix("entries=").toIntOrNull() ?: 0
                    line.startsWith("sample=") -> samples += line.removePrefix("sample=")
                }
            }
            return ObbStationHit(found, name, offset, size, entries, samples)
        }
    }
}
