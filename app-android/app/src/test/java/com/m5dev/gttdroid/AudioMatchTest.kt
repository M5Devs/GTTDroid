/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.AudioFormat
import com.m5dev.gttdroid.domain.AudioMatch
import com.m5dev.gttdroid.domain.AudioTarget
import com.m5dev.gttdroid.domain.StationAudioProfile
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Why custom tracks used to play slow: the slot plays at its own rate and
 * channel count. These tests pin the decision the studio shows and hands to
 * gtt-core, and the parsing of what gtt-core reports back.
 */
class AudioMatchTest {
    private fun profile(rate: Int, channels: Int) = StationAudioProfile.parse(
        "found=1|rate=$rate|channels=$channels|bitrate=64|slots=17|parsed=16|agree=16|" +
            "name=track_01",
    )

    @Test
    fun autoFollowsTheStationSoStereoIsConverted() {
        val match = AudioMatch(
            target = AudioTarget.Auto,
            station = profile(32000, 1),
            source = AudioFormat(44100, 2),
        )
        assertEquals(AudioFormat(32000, 1), match.targetFormat)
        assertEquals("32 kHz Mono", match.targetFormat.label)
        assertTrue(match.needsConversion)
        assertFalse(match.guessed)
        /* 0 means "read it from the station" on the native side. */
        assertEquals(0, match.target.nativeRate)
        assertEquals(0, match.target.nativeChannels)
    }

    @Test
    fun tracksAlreadyAtTheStationFormatAreCopiedUntouched() {
        val match = AudioMatch(AudioTarget.Auto, profile(32000, 1), AudioFormat(32000, 1))
        assertFalse(match.needsConversion)
    }

    @Test
    fun anUnreadableStationFallsBackTo32kMonoAndSaysSo() {
        val match = AudioMatch(AudioTarget.Auto, station = null, source = AudioFormat(48000, 2))
        assertEquals(AudioFormat.FALLBACK, match.targetFormat)
        assertTrue(match.guessed)
        assertTrue(match.needsConversion)

        val parsedButMissing = AudioMatch(
            AudioTarget.Auto,
            StationAudioProfile.parse("found=0|rate=0|channels=0")!!,
            AudioFormat(48000, 2),
        )
        assertEquals(AudioFormat.FALLBACK, parsedButMissing.targetFormat)
        assertTrue(parsedButMissing.guessed)
    }

    @Test
    fun aFixedTargetOverridesTheStation() {
        val fixed = AudioTarget.Fixed(AudioFormat(44100, 2))
        val match = AudioMatch(fixed, profile(32000, 1), AudioFormat(44100, 2))
        assertEquals(AudioFormat(44100, 2), match.targetFormat)
        assertFalse(match.needsConversion)
        assertFalse(match.guessed)
        assertEquals(44100, fixed.nativeRate)
        assertEquals(2, fixed.nativeChannels)
    }

    @Test
    fun theTargetSurvivesARestart() {
        for (target in AudioTarget.CHOICES) {
            assertEquals(target, AudioTarget.fromPrefs(AudioTarget.toPrefs(target)))
        }
        assertEquals(AudioTarget.Auto, AudioTarget.fromPrefs(null))
        assertEquals(AudioTarget.Auto, AudioTarget.fromPrefs(""))
        assertEquals(AudioTarget.Auto, AudioTarget.fromPrefs("fix:0:1"))
        assertEquals(AudioTarget.Auto, AudioTarget.fromPrefs("fix:x:2"))
        assertEquals(AudioTarget.Auto, AudioTarget.fromPrefs("nonsense"))
    }

    @Test
    fun malformedProfileLinesAreRejectedInsteadOfGuessed() {
        assertNull(StationAudioProfile.parse(""))
        assertNull(StationAudioProfile.parse("found=1"))
        assertNull(StationAudioProfile.parse("found=1|rate=abc|channels=1"))
        val parsed = StationAudioProfile.parse("found=1|rate=32000|channels=1")!!
        assertEquals(0, parsed.bitrateKbps)
        assertNull(parsed.slotName)
    }

    @Test
    fun rateLabelsMatchTheOnesGttCorePrints() {
        assertEquals("32 kHz", AudioFormat.rateLabel(32000))
        assertEquals("44.1 kHz", AudioFormat.rateLabel(44100))
        assertEquals("48 kHz", AudioFormat.rateLabel(48000))
        assertEquals("22.05 kHz", AudioFormat.rateLabel(22050))
        assertEquals("11.03 kHz", AudioFormat.rateLabel(11025))
        assertEquals("unknown", AudioFormat.rateLabel(0))
    }
}
