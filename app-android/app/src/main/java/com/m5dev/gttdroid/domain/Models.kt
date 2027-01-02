/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

/** One Central Directory record, as returned by the JNI bridge. */
data class ZipEntryInfo(
    val name: String,
    val method: Int,
    val compressedSize: Long,
    val uncompressedSize: Long,
    val crc32: Long,
    val dataOffset: Long,
    val flags: Int,
) {
    val isStore: Boolean get() = method == 0
    val isEncrypted: Boolean get() = (flags and 1) != 0

    companion object {
        fun fromRow(row: Array<String>): ZipEntryInfo? {
            if (row.size < 7) return null
            val method = row[1].toIntOrNull() ?: return null
            val compressed = row[2].toLongOrNull() ?: return null
            val uncompressed = row[3].toLongOrNull() ?: return null
            val crc = row[4].toLongOrNull() ?: return null
            val offset = row[5].toLongOrNull() ?: return null
            val flags = row[6].toIntOrNull() ?: return null
            return ZipEntryInfo(row[0], method, compressed, uncompressed, crc, offset, flags)
        }
    }
}

/** One .osw.idx entry. */
data class OsuEntryInfo(
    val name: String,
    val offset: Long,
    val size: Long,
    val crc32: Long?,
) {
    companion object {
        fun fromRow(row: Array<String>): OsuEntryInfo? {
            if (row.size < 4) return null
            val offset = row[1].toLongOrNull() ?: return null
            val size = row[2].toLongOrNull() ?: return null
            val crc = row[3].toLongOrNull()
            return OsuEntryInfo(row[0], offset, size, if (crc != null && crc >= 0) crc else null)
        }
    }
}

/**
 * Real problems only: ID3 tags are stripped while packing, so they are not
 * listed here and never turn a chip red.
 *
 * NOT_AUDIO and NO_FRAME are kept apart because the advice differs: a wrong
 * container ("this is an M4A file, convert it") is not the same failure as an
 * MP3 whose payload really holds no frame ("download it again").
 */
enum class AudioIssue {
    NOT_AUDIO,
    STEREO,
    NO_FRAME,
    VBR,
    WAV_NOT_SFX,
}

/**
 * What the native probe saw. The probe seeks past ID3v2 tags instead of
 * reading a fixed prefix, so a downloader MP3 with a megabyte of cover art
 * reports its real frames — and `id3Bytes` says how much was skipped.
 *
 * `kind` is [GttAudioKind]; `kindName` is the native label ("M4A/MP4", "OGG",
 * ...) and is what the user is shown when the container is wrong.
 */
data class AudioProbe(
    val kind: Int,
    val channels: Int,
    val sampleRate: Int,
    val bitrateKbps: Int,
    val hasId3: Boolean,
    val isVbr: Boolean,
    val hasFrame: Boolean,
    val id3Bytes: Long = 0,
    val id3Tags: Int = 0,
    val kindName: String = "",
) {
    val isMono: Boolean get() = channels == 1
    val isMp3: Boolean get() = kind == GttAudioKind.MP3
    val isWav: Boolean get() = kind == GttAudioKind.WAV

    /** Problems the game cares about (VBR is informational only). */
    fun issues(fileName: String): List<AudioIssue> {
        val issues = mutableListOf<AudioIssue>()
        if (!isMp3 && !isWav) {
            issues += AudioIssue.NOT_AUDIO
            return issues
        }
        if (channels > 1) issues += AudioIssue.STEREO
        if (isMp3 && !hasFrame) issues += AudioIssue.NO_FRAME
        if (isVbr) issues += AudioIssue.VBR
        val base = fileName.substringAfterLast('/')
        if (isWav && !base.startsWith("sound_", ignoreCase = true)) {
            issues += AudioIssue.WAV_NOT_SFX
        }
        return issues
    }

    companion object {
        /**
         * Parses `kind|channels|rate|kbps|has_id3|is_vbr|has_frame|id3_bytes|
         * id3_tags|kind_name`. The last three are optional so a cached line
         * from an older build still reads.
         */
        fun parse(raw: String): AudioProbe? {
            val parts = raw.split('|')
            if (parts.size < 7) return null
            val values = parts.take(9).map { it.toIntOrNull() ?: return null }
            return AudioProbe(
                kind = values[0],
                channels = values[1],
                sampleRate = values[2],
                bitrateKbps = values[3],
                hasId3 = values[4] != 0,
                isVbr = values[5] != 0,
                hasFrame = values[6] != 0,
                id3Bytes = if (values.size > 7) values[7].toLong() else 0L,
                id3Tags = if (values.size > 8) values[8] else 0,
                kindName = parts.getOrNull(9)?.trim().orEmpty(),
            )
        }
    }
}

/** Native `gtt_audio_kind` values, in the order of the C enum. */
object GttAudioKind {
    const val UNKNOWN = 0
    const val MP3 = 1
    const val WAV = 2
    const val M4A = 3
    const val WEBM = 4
    const val OGG = 5
    const val FLAC = 6
    const val AAC = 7
}

/** Result of packing a folder into .osw + .osw.idx. */
data class PackOutcome(
    val count: Long,
    val bytes: Long,
    val warnings: List<String>,
) {
    companion object {
        fun parse(lines: Array<String>): PackOutcome {
            var count = 0L
            var bytes = 0L
            val warnings = mutableListOf<String>()
            for (line in lines) {
                when {
                    line.startsWith("count=") -> count = line.removePrefix("count=").toLongOrNull() ?: 0L
                    line.startsWith("bytes=") -> bytes = line.removePrefix("bytes=").toLongOrNull() ?: 0L
                    line.startsWith("warning=") -> warnings += line.removePrefix("warning=")
                }
            }
            return PackOutcome(count, bytes, warnings)
        }
    }
}

/** Folder scan used by the Radio Studio screen. */
data class ScanReport(
    val tracks: List<TrackInfo>,
    val warnings: List<String>,
    val error: String?,
) {
    companion object {
        fun parse(lines: Array<String>): ScanReport {
            val tracks = mutableListOf<TrackInfo>()
            val warnings = mutableListOf<String>()
            var error: String? = null
            for (line in lines) {
                when {
                    line.startsWith("T|") -> {
                        val parts = line.split('|')
                        if (parts.size >= 3) {
                            val size = parts[2].toLongOrNull() ?: 0L
                            tracks += TrackInfo(parts[1], size)
                        }
                    }
                    line.startsWith("W|") -> warnings += line.removePrefix("W|")
                    line.startsWith("E|") -> error = line.removePrefix("E|")
                }
            }
            return ScanReport(tracks, warnings, error)
        }
    }
}

data class TrackInfo(val path: String, val size: Long) {
    val name: String get() = path.substringAfterLast('/')
}

/** Station configuration shared with the AML plugin. */
data class RadioConfig(
    val stationName: String = "GTT Radio",
    val folder: String = "",
    val icon: String = "",
    val volume: Int = 80,
    val shuffle: Boolean = true,
    val playback: String = "random",
    val mode: String = "custom",
    val enabled: Boolean = true,
    val autostart: Boolean = true,
    val recursive: Boolean = true,
) {
    companion object {
        val DEFAULTS = RadioConfig()

        fun fromPairs(pairs: Array<String>): RadioConfig {
            val map = HashMap<String, String>()
            var index = 0
            while (index + 1 < pairs.size) {
                map[pairs[index]] = pairs[index + 1]
                index += 2
            }
            val defaults = DEFAULTS
            val playback = when (map["playback"]) {
                "sequential", "radio", "random" -> map["playback"]!!
                else -> if ((map["shuffle"] ?: "1") == "0") "sequential" else "random"
            }
            return RadioConfig(
                stationName = map["name"]?.takeIf { it.isNotBlank() } ?: defaults.stationName,
                folder = map["folder"] ?: "",
                icon = map["icon"] ?: "",
                volume = (map["volume"]?.toIntOrNull() ?: defaults.volume).coerceIn(0, 100),
                shuffle = playback == "random",
                playback = playback,
                mode = if (map["mode"] == "replace") "replace" else "custom",
                enabled = (map["enabled"] ?: "1") != "0",
                autostart = (map["autostart"] ?: "1") != "0",
                recursive = (map["recursive"] ?: "1") != "0",
            )
        }
    }
}

/**
 * Folder diff against the last synced manifest. Produced by
 * GttNative.radioRescan(); counts are cheap to compute (name + size + mtime).
 */
data class RadioDiff(
    val changed: Boolean,
    val baseline: Boolean,
    val added: List<String>,
    val removed: List<String>,
    val modified: List<String>,
    val tracks: List<TrackInfo>,
    val warnings: List<String>,
    val error: String?,
) {
    companion object {
        fun parse(lines: Array<String>): RadioDiff {
            var changed = false
            var baseline = false
            val added = mutableListOf<String>()
            val removed = mutableListOf<String>()
            val modified = mutableListOf<String>()
            val tracks = mutableListOf<TrackInfo>()
            val warnings = mutableListOf<String>()
            var error: String? = null
            for (line in lines) {
                when {
                    line.startsWith("changed=") -> changed = line.removePrefix("changed=") == "1"
                    line.startsWith("baseline=") -> baseline = line.removePrefix("baseline=") == "1"
                    line.startsWith("A|") -> added += line.removePrefix("A|")
                    line.startsWith("R|") -> removed += line.removePrefix("R|")
                    line.startsWith("M|") -> modified += line.removePrefix("M|")
                    line.startsWith("T|") -> {
                        val parts = line.split('|')
                        if (parts.size >= 3) {
                            tracks += TrackInfo(parts[1], parts[2].toLongOrNull() ?: 0L)
                        }
                    }
                    line.startsWith("W|") -> warnings += line.removePrefix("W|")
                    line.startsWith("E|") -> error = line.removePrefix("E|")
                }
            }
            return RadioDiff(
                changed = changed,
                baseline = baseline,
                added = added,
                removed = removed,
                modified = modified,
                tracks = tracks,
                warnings = warnings,
                error = error,
            )
        }
    }
}
