/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.InstallEstimate
import com.m5dev.gttdroid.domain.ObbStationHit
import com.m5dev.gttdroid.domain.spacePlan
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The numbers the install screen shows before Apply: the exact size from
 * gtt-core, and what the OBB lookup reported. Both are plain text lines from
 * the JNI bridge, so parsing is where a silent misreport would start.
 */
class InstallEstimateTest {
    @Test
    fun oneCompilationCostsOneCopyNotOnePerSlot() {
        /* 16 slots, one 53.6 MB track: gtt-core writes it once. */
        val estimate = InstallEstimate.parse(
            "osw=56192000|idx=328|replaced=16|entries=18|fits=1",
        )
        assertEquals(56192000L, estimate?.oswBytes)
        assertEquals(328L, estimate?.idxBytes)
        assertEquals(16, estimate?.replaced)
        assertEquals(18, estimate?.entries)
        assertTrue(estimate!!.fits)
        assertEquals(56192328L, estimate.totalBytes)
    }

    @Test
    fun oneCopyFitsWhereSixteenCopiesWouldNot() {
        val free = 900_000_000L
        val estimate = InstallEstimate.parse(
            "osw=56192000|idx=328|replaced=16|entries=18|fits=1",
        )!!
        val plan = spacePlan(trackBytes = estimate.totalBytes, freeBytes = free)
        assertTrue(plan.ok)
        /* The old pipeline wrote 16 copies; that must not fit. */
        val duplicated = spacePlan(
            trackBytes = 16L * 56192000L,
            freeBytes = free,
        )
        assertFalse(duplicated.ok)
    }

    @Test
    fun fitsZeroIsReportedAsTooLargeForTheIndex() {
        val estimate = InstallEstimate.parse(
            "osw=100|idx=4|replaced=0|entries=1|fits=0",
        )!!
        assertFalse(estimate.fits)
    }

    @Test
    fun malformedLinesAreRejectedInsteadOfGuessed() {
        assertNull(InstallEstimate.parse(""))
        assertNull(InstallEstimate.parse("osw=100"))
        assertNull(InstallEstimate.parse("osw=abc|idx=4"))
        assertNull(InstallEstimate.parse("garbage"))
    }

    @Test
    fun obbHitCarriesTheEntryAndItsWindow() {
        val hit = ObbStationHit.parse(
            arrayOf(
                "found=1",
                "entries=1703",
                "name=Audio/Streams/MH.osw",
                "offset=123456",
                "size=52428800",
                "method=0",
            ),
        )
        assertTrue(hit.found)
        assertEquals("Audio/Streams/MH.osw", hit.name)
        assertEquals(123456L, hit.offset)
        assertEquals(52428800L, hit.size)
        assertEquals(1703, hit.entries)
        assertTrue(hit.samples.isEmpty())
    }

    @Test
    fun obbMissKeepsTheSamplesForTheLog() {
        val hit = ObbStationHit.parse(
            arrayOf(
                "found=0",
                "entries=2",
                "sample=audio/STREAMS/CS.osw",
                "sample=Audio/Streams/BE.OSW",
            ),
        )
        assertFalse(hit.found)
        assertNull(hit.name)
        assertEquals(listOf("audio/STREAMS/CS.osw", "Audio/Streams/BE.OSW"), hit.samples)
    }
}
