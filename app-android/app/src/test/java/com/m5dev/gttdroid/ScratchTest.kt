/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.data.Revert
import com.m5dev.gttdroid.data.Scratch
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/** The names the sweep may delete, and how a revert is planned. */
class ScratchTest {
    @Test
    fun sweepOnlyOwnsItsOwnCacheTrees() {
        assertTrue(Scratch.isCacheEntry("apply-1699"))
        assertTrue(Scratch.isCacheEntry("selection"))
        assertTrue(Scratch.isCacheEntry("studio"))
        assertTrue(Scratch.isCacheEntry("imports"))
        assertTrue(Scratch.isCacheEntry("restore-WEASEL"))
        assertFalse(Scratch.isCacheEntry("image_cache"))
        assertFalse(Scratch.isCacheEntry("okhttp"))
        assertFalse(Scratch.isCacheEntry("Album Art"))
    }

    @Test
    fun tempNamesAreTheOnesWeWrite() {
        assertTrue(Scratch.isStationTemp("WEASEL.osw.tmp"))
        assertTrue(Scratch.isStationTemp("WEASEL.osw.idx.tmp"))
        assertFalse(Scratch.isStationTemp("WEASEL.osw"))
        assertFalse(Scratch.isStationTemp("WEASEL.osw.idx"))
    }

    @Test
    fun revertKeepsNoBytesWhenTheObbCanServe() {
        /* First install over the game's station: nothing is copied. */
        assertEquals(Revert.OBB, Revert.marker(hadOriginal = true, fromObb = true))
        /* OBB unreadable: the copy is the only way back, so it stays. */
        assertEquals(Revert.COPY, Revert.marker(hadOriginal = true, fromObb = false))
        /* Adding a station the game did not ship: revert deletes ours. */
        assertEquals(Revert.CREATED, Revert.marker(hadOriginal = false, fromObb = true))
        assertEquals(Revert.CREATED, Revert.marker(hadOriginal = false, fromObb = false))
    }
}
