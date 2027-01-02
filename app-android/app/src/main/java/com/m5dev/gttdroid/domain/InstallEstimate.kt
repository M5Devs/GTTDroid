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
    /** Format the replaced slots will play at; 0 Hz when audio is copied. */
    val targetSampleRate: Int = 0,
    val targetChannels: Int = 0,
    /** Tracks that will be decoded, resampled and re-encoded. */
    val converted: Int = 0,
    /** True when [oswBytes] is an estimate because tracks are converted. */
    val approximate: Boolean = false,
    /** True when the target came from the station's own slots. */
    val profileFound: Boolean = false,
) {
    val totalBytes: Long get() = oswBytes + idxBytes

    val target: AudioFormat?
        get() = if (targetSampleRate > 0 && targetChannels > 0) {
            AudioFormat(targetSampleRate, targetChannels)
        } else {
            null
        }

    companion object {
        /**
         * Parses the bridge line:
         * `osw=|idx=|replaced=|entries=|fits=|rate=|channels=|converted=|approximate=|profile=`
         */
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
                targetSampleRate = fields["rate"]?.toIntOrNull() ?: 0,
                targetChannels = fields["channels"]?.toIntOrNull() ?: 0,
                converted = fields["converted"]?.toIntOrNull() ?: 0,
                approximate = fields["approximate"] == "1",
                profileFound = fields["profile"] == "1",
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
    /** ZIP method of the hit: 0 = STORE (streamable), 8 = DEFLATE. */
    val method: Int = 0,
    /** `<code>.<ext>` that was asked for, used in diagnostics only. */
    val code: String = "",
) {
    companion object {
        fun parse(lines: Array<String>): ObbStationHit {
            var found = false
            var name: String? = null
            var offset = 0L
            var size = 0L
            var entries = 0
            var method = 0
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
                    line.startsWith("method=") ->
                        method = line.removePrefix("method=").toIntOrNull() ?: 0
                }
            }
            return ObbStationHit(found, name, offset, size, entries, samples, method)
        }
    }
}
