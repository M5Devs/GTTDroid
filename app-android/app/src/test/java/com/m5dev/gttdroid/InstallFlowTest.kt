/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.data.PathCheck
import com.m5dev.gttdroid.data.PathStatus
import com.m5dev.gttdroid.data.RebuildOutcome
import com.m5dev.gttdroid.domain.spacePlan
import com.m5dev.gttdroid.domain.trackState
import com.m5dev.gttdroid.domain.AudioProbe
import com.m5dev.gttdroid.domain.TrackState
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class InstallFlowTest {
    @Test
    fun spacePlanMatchesTheApplyLine() {
        val gib = 1024L * 1024 * 1024
        val plan = spacePlan(trackBytes = 210 * 1024 * 1024, freeBytes = gib)
        assertEquals(210L * 1024 * 1024, plan.neededBytes)
        assertTrue(plan.ok)
        assertFalse(plan.tight)

        val tight = spacePlan(trackBytes = 210 * 1024 * 1024, freeBytes = 300L * 1024 * 1024)
        assertTrue(tight.ok)
        assertTrue(tight.tight)
    }

    @Test
    fun spacePlanRefusesWhenStorageIsTooSmall() {
        val plan = spacePlan(trackBytes = 500L * 1024 * 1024, freeBytes = 100L * 1024 * 1024)
        assertFalse(plan.ok)
    }

    @Test
    fun spacePlanCountsTheBackupCopy() {
        val plan = spacePlan(trackBytes = 100, freeBytes = 150, extraBytes = 100)
        assertEquals(200, plan.neededBytes)
        assertFalse(plan.ok)
    }

    @Test
    fun taggedTracksAreCleanedNotFlagged() {
        val tagged = AudioProbe.parse("1|1|44100|128|1|0|1")
        assertEquals(TrackState.AUTO_CLEANED, trackState(tagged))

        val clean = AudioProbe.parse("1|1|44100|128|0|0|1")
        assertEquals(TrackState.READY, trackState(clean))

        val broken = AudioProbe.parse("1|0|0|0|1|0|0")
        assertEquals(TrackState.UNREADABLE, trackState(broken))

        assertEquals(TrackState.UNREADABLE, trackState(null))
    }

    @Test
    fun rebuildOutcomeParsesNativeLines() {
        val outcome = RebuildOutcome.parse(
            arrayOf("replaced=6", "entries=11", "bytes=53477376", "warning=one"),
        )
        assertEquals(6, outcome.replaced)
        assertEquals(11, outcome.entries)
        assertEquals(53_477_376L, outcome.bytes)
        assertEquals(listOf("one"), outcome.warnings)
    }

    @Test
    fun pathStatusIsAvailableForLocalisedLabels() {
        val report = PathCheck.inspect("   ")
        assertEquals(PathStatus.EMPTY, report.status)
    }
}
