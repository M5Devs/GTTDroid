/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

/**
 * An audio layout: sample rate in Hz and channel count.
 *
 * The game plays a station slot at whatever rate and channel count its MPEG
 * frames carry, so a 44.1 kHz stereo track dropped into a 32 kHz mono slot
 * plays slow and pitched down. Everything here exists to prevent that.
 */
data class AudioFormat(val sampleRateHz: Int, val channels: Int) {
    /** "44.1 kHz Stereo" */
    val label: String get() = "${rateLabel(sampleRateHz)} ${if (channels > 1) "Stereo" else "Mono"}"

    companion object {
        val FALLBACK = AudioFormat(32000, 1)

        /** Mirrors gtt_audio_rate_label(): "32 kHz", "44.1 kHz", "22.05 kHz". */
        fun rateLabel(hz: Int): String = when {
            hz <= 0 -> "unknown"
            hz % 1000 == 0 -> "${hz / 1000} kHz"
            hz % 100 == 0 -> "${hz / 1000}.${(hz % 1000) / 100} kHz"
            else -> {
                val hundredths = ((hz % 1000) * 100 + 500) / 1000
                "${hz / 1000}.${hundredths.toString().padStart(2, '0')} kHz"
            }
        }
    }
}

/** Where the target audio format comes from. */
sealed interface AudioTarget {
    /** Follow the station: read its slots and convert to what they play at. */
    data object Auto : AudioTarget

    /** Force a format, for a modded APK or a station that cannot be parsed. */
    data class Fixed(val format: AudioFormat) : AudioTarget

    /** Values the native rebuild expects; 0 means "auto". */
    val nativeRate: Int get() = when (this) {
        is Auto -> 0
        is Fixed -> format.sampleRateHz
    }

    val nativeChannels: Int get() = when (this) {
        is Auto -> 0
        is Fixed -> format.channels
    }

    companion object {
        /** The choices the advanced row offers. */
        val CHOICES: List<AudioTarget> = listOf(
            Auto,
            Fixed(AudioFormat(32000, 1)),
            Fixed(AudioFormat(44100, 1)),
            Fixed(AudioFormat(44100, 2)),
            Fixed(AudioFormat(48000, 2)),
        )

        fun fromPrefs(raw: String?): AudioTarget {
            if (raw == null || raw == "auto") return Auto
            val parts = raw.split(':')
            if (parts.size == 3 && parts[0] == "fix") {
                val rate = parts[1].toIntOrNull()
                val channels = parts[2].toIntOrNull()
                if (rate != null && channels != null && rate > 0 && channels > 0) {
                    return Fixed(AudioFormat(rate, channels))
                }
            }
            return Auto
        }

        fun toPrefs(target: AudioTarget): String = when (target) {
            is Auto -> "auto"
            is Fixed -> "fix:${target.format.sampleRateHz}:${target.format.channels}"
        }
    }
}

/** What the station's own music slots play at, read from the archive. */
data class StationAudioProfile(
    val found: Boolean,
    val format: AudioFormat,
    val bitrateKbps: Int,
    val slotsParsed: Int,
    val slotsAgreeing: Int,
    val slotName: String?,
) {
    companion object {
        /** Parses `found=|rate=|channels=|bitrate=|slots=|parsed=|agree=|name=`. */
        fun parse(line: String): StationAudioProfile? {
            val fields = line.split('|').mapNotNull { part ->
                val index = part.indexOf('=')
                if (index <= 0) null else part.substring(0, index) to part.substring(index + 1)
            }.toMap()
            val rate = fields["rate"]?.toIntOrNull() ?: return null
            val channels = fields["channels"]?.toIntOrNull() ?: return null
            return StationAudioProfile(
                found = fields["found"] == "1",
                format = AudioFormat(rate, channels),
                bitrateKbps = fields["bitrate"]?.toIntOrNull() ?: 0,
                slotsParsed = fields["parsed"]?.toIntOrNull() ?: 0,
                slotsAgreeing = fields["agree"]?.toIntOrNull() ?: 0,
                slotName = fields["name"]?.takeIf { it.isNotEmpty() },
            )
        }
    }
}

/**
 * The sentence the studio shows above the install button:
 * "44.1 kHz Stereo to 32 kHz Mono, converted automatically".
 */
data class AudioMatch(
    val target: AudioTarget,
    val station: StationAudioProfile?,
    val source: AudioFormat?,
) {
    /** What the slots will play at once the install finishes. */
    val targetFormat: AudioFormat
        get() = when (target) {
            is AudioTarget.Auto -> station?.takeIf { it.found }?.format ?: AudioFormat.FALLBACK
            is AudioTarget.Fixed -> target.format
        }

    /** The source plays at the wrong speed unless it is converted. */
    val needsConversion: Boolean
        get() = source != null &&
            (source.sampleRateHz != targetFormat.sampleRateHz || source.channels != targetFormat.channels)

    /** True when the target had to be guessed because no slot parsed. */
    val guessed: Boolean
        get() = target is AudioTarget.Auto && (station == null || !station.found)
}
