/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.DEFAULT_STATION_CODE
import com.m5dev.gttdroid.domain.GTA_STATIONS
import com.m5dev.gttdroid.domain.stationByCode
import com.m5dev.gttdroid.domain.stationOrDefault
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class StationsTest {
    @Test
    fun stationListMatchesVanillaCodes() {
        assertEquals(
            listOf("MH", "CH", "CO", "CR", "DS", "HC", "MR", "NJ", "RE", "RG", "TK"),
            GTA_STATIONS.map { it.code },
        )
    }

    @Test
    fun policeRadioIsNeverOffered() {
        assertNull(stationByCode("AA"))
        assertFalse(GTA_STATIONS.any { it.code == "AA" })
    }

    @Test
    fun defaultStationIsRadioLosSantosAndRecommended() {
        assertEquals("MH", DEFAULT_STATION_CODE)
        val station = stationOrDefault(DEFAULT_STATION_CODE)
        assertEquals("MH", station.code)
        assertTrue(station.recommended)
        assertEquals(1, GTA_STATIONS.count { it.recommended })
    }

    @Test
    fun everyStationHasADistinctStringResource() {
        val resources = GTA_STATIONS.map { it.nameRes }
        assertEquals(resources.size, resources.distinct().size)
        GTA_STATIONS.forEach { assertNotNull(stationByCode(it.code)) }
    }

    @Test
    fun unknownCodeFallsBackToTheDefault() {
        assertEquals(DEFAULT_STATION_CODE, stationOrDefault("ZZ").code)
    }
}
