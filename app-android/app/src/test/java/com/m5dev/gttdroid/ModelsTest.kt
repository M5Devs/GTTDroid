/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.AudioIssue
import com.m5dev.gttdroid.domain.AudioProbe
import com.m5dev.gttdroid.domain.OsuEntryInfo
import com.m5dev.gttdroid.domain.PackOutcome
import com.m5dev.gttdroid.domain.RadioDiff
import com.m5dev.gttdroid.domain.RadioConfig
import com.m5dev.gttdroid.domain.ScanReport
import com.m5dev.gttdroid.domain.ZipEntryInfo
import com.m5dev.gttdroid.domain.TrackState
import com.m5dev.gttdroid.domain.problem
import com.m5dev.gttdroid.domain.trackState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ModelsTest {
    @Test
    fun zipEntryRowParsing() {
        val entry = ZipEntryInfo.fromRow(
            arrayOf("audio/streams/GENRL", "0", "1234", "1234", "305419896", "4096", "0"),
        )
        assertEquals("audio/streams/GENRL", entry?.name)
        assertEquals(1234L, entry?.compressedSize)
        assertTrue(entry!!.isStore)
        assertFalse(entry.isEncrypted)

        val deflated = ZipEntryInfo.fromRow(
            arrayOf("a", "8", "10", "20", "1", "30", "1"),
        )
        assertFalse(deflated!!.isStore)
        assertTrue(deflated.isEncrypted)

        assertNull(ZipEntryInfo.fromRow(arrayOf("broken")))
        assertNull(ZipEntryInfo.fromRow(arrayOf("a", "x", "1", "1", "1", "1", "1")))
    }

    @Test
    fun oswEntryRowParsing() {
        val entry = OsuEntryInfo.fromRow(arrayOf("track_01.mp3", "0", "1024", "77"))
        assertEquals("track_01.mp3", entry?.name)
        assertEquals(1024L, entry?.size)
        assertEquals(77L, entry?.crc32)

        val withoutCrc = OsuEntryInfo.fromRow(arrayOf("track_02.mp3", "1024", "10", "-1"))
        assertNull(withoutCrc?.crc32)
        assertNull(OsuEntryInfo.fromRow(arrayOf("only-name")))
    }

    @Test
    fun audioProbeFlagsGameProblems() {
        val monoMp3 = AudioProbe.parse("1|1|44100|128|0|0|1")
        assertEquals(1, monoMp3?.kind)
        assertTrue(monoMp3!!.isMono)
        assertTrue(monoMp3.hasFrame)
        assertTrue(monoMp3.issues("track_01.mp3").isEmpty())

        /* Tagged files are cleaned while packing, so they are not a problem. */
        val stereoWithTag = AudioProbe.parse("1|2|48000|192|1|1|1")!!
        val issues = stereoWithTag.issues("song.mp3")
        assertTrue(issues.contains(AudioIssue.STEREO))
        assertTrue(issues.contains(AudioIssue.VBR))
        assertFalse(issues.contains(AudioIssue.NO_FRAME))

        /* Nothing but a tag: no frame to play, and that is a real problem. */
        val tagOnly = AudioProbe.parse("1|0|0|0|1|0|0")!!
        assertTrue(tagOnly.issues("broken.mp3").contains(AudioIssue.NO_FRAME))

        val wav = AudioProbe.parse("2|1|22050|0|0|0|0")!!
        assertTrue(wav.issues("track_01.wav").contains(AudioIssue.WAV_NOT_SFX))
        assertFalse(wav.issues("sound_01.wav").contains(AudioIssue.WAV_NOT_SFX))

        assertEquals(
            AudioIssue.NOT_AUDIO,
            AudioProbe.parse("0|0|0|0|0|0|0")!!.issues("x.mp3").first(),
        )
        assertNull(AudioProbe.parse("1|1"))
    }

    @Test
    fun audioProbeReadsTheExtraFields() {
        /* A downloader MP3 with 300 KB of cover art: the tag is skipped, the
         * frames are real, so the track is installable and only cleaned. */
        val cover = AudioProbe.parse("1|1|44100|128|1|0|1|300010|1|MP3")!!
        assertEquals(300_010L, cover.id3Bytes)
        assertEquals(1, cover.id3Tags)
        assertEquals("MP3", cover.kindName)
        assertTrue(cover.hasFrame)
        assertEquals(TrackState.AUTO_CLEANED, trackState(cover))
        assertNull(cover.problem("wegz.mp3"))

        /* An M4A renamed to .mp3: named, not silently installed. */
        val m4a = AudioProbe.parse("3|2|44100|0|0|0|0|0|0|M4A/MP4")!!
        assertEquals(TrackState.UNREADABLE, trackState(m4a))
        assertEquals(AudioIssue.NOT_AUDIO, m4a.problem("wegz.mp3"))
        assertEquals("M4A/MP4", m4a.kindName)

        /* Tags and nothing else: a different failure, a different message. */
        val tagOnly = AudioProbe.parse("1|0|0|0|1|0|0|4096|1|MP3")!!
        assertEquals(AudioIssue.NO_FRAME, tagOnly.problem("broken.mp3"))

        /* Stereo is fixed by the down-mix, so it never turns a chip red. */
        val stereo = AudioProbe.parse("1|2|48000|192|0|0|1|0|0|MP3")!!
        assertEquals(AudioIssue.STEREO, stereo.problem("track_01.mp3"))
        assertEquals(TrackState.READY, trackState(stereo))

        assertEquals(AudioIssue.NOT_AUDIO, (null as AudioProbe?).problem("x.mp3"))
    }

    @Test
    fun packOutcomeParsing() {
        val outcome = PackOutcome.parse(
            arrayOf("count=3", "bytes=4096", "warning=track_01.mp3 is stereo"),
        )
        assertEquals(3L, outcome.count)
        assertEquals(4096L, outcome.bytes)
        assertEquals(listOf("track_01.mp3 is stereo"), outcome.warnings)
    }

    @Test
    fun scanReportParsing() {
        val report = ScanReport.parse(
            arrayOf("T|/music/a.mp3|100", "T|/music/b.wav|200", "W|small file", "E|boom"),
        )
        assertEquals(2, report.tracks.size)
        assertEquals("a.mp3", report.tracks[0].name)
        assertEquals("boom", report.error)
        assertEquals(listOf("small file"), report.warnings)
    }

    @Test
    fun radioDiffParsing() {
        val diff = RadioDiff.parse(
            arrayOf(
                "changed=1",
                "baseline=0",
                "added=2",
                "removed=1",
                "modified=1",
                "A|new1.mp3",
                "A|sub/new2.mp3",
                "R|gone.mp3",
                "M|edited.mp3",
                "T|/music/new1.mp3|100",
                "T|/music/edited.mp3|200",
                "W|small file skipped",
            ),
        )
        assertTrue(diff.changed)
        assertFalse(diff.baseline)
        assertEquals(listOf("new1.mp3", "sub/new2.mp3"), diff.added)
        assertEquals(listOf("gone.mp3"), diff.removed)
        assertEquals(listOf("edited.mp3"), diff.modified)
        assertEquals(2, diff.tracks.size)
        assertEquals(listOf("small file skipped"), diff.warnings)
        assertNull(diff.error)

        val upToDate = RadioDiff.parse(arrayOf("changed=0", "baseline=0", "E|boom"))
        assertFalse(upToDate.changed)
        assertEquals("boom", upToDate.error)
    }

    @Test
    fun radioConfigPairsRoundTrip() {
        val pairs = arrayOf(
            "name", "Mahraganat FM",
            "folder", "/sdcard/Music/Mahraganat",
            "icon", "",
            "volume", "55",
            "shuffle", "0",
            "mode", "replace",
            "enabled", "0",
            "autostart", "1",
            "recursive", "0",
        )
        val config = RadioConfig.fromPairs(pairs)
        assertEquals("Mahraganat FM", config.stationName)
        assertEquals("/sdcard/Music/Mahraganat", config.folder)
        assertEquals(55, config.volume)
        assertFalse(config.shuffle)
        assertEquals("replace", config.mode)
        assertFalse(config.enabled)
        assertTrue(config.autostart)
        assertFalse(config.recursive)

        val defaults = RadioConfig.fromPairs(arrayOf("volume", "1000", "mode", "weird"))
        assertEquals(100, defaults.volume)
        assertEquals("custom", defaults.mode)
        assertEquals("GTT Radio", defaults.stationName)

        val radio = RadioConfig.fromPairs(arrayOf("playback", "radio"))
        assertEquals("radio", radio.playback)
        assertFalse(radio.shuffle)
        val legacy = RadioConfig.fromPairs(arrayOf("shuffle", "0"))
        assertEquals("sequential", legacy.playback)
    }
}
