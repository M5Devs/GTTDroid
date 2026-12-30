/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.formatBytes
import com.m5dev.gttdroid.domain.hasEnoughSpace
import com.m5dev.gttdroid.domain.progressFraction
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FormatTest {
    @Test
    fun bytesUseBinaryUnits() {
        assertEquals("0 B", formatBytes(0))
        assertEquals("512 B", formatBytes(512))
        assertEquals("1.0 KB", formatBytes(1024))
        assertEquals("1.5 MB", formatBytes(1536L * 1024))
        assertEquals("2.0 GB", formatBytes(2L * 1024 * 1024 * 1024))
        assertEquals("-", formatBytes(-1))
    }

    @Test
    fun progressIsClamped() {
        assertEquals(0f, progressFraction(0, 0), 0.0001f)
        assertEquals(0.5f, progressFraction(50, 100), 0.0001f)
        assertEquals(1f, progressFraction(200, 100), 0.0001f)
        assertEquals(0f, progressFraction(-5, 100), 0.0001f)
    }

    @Test
    fun spaceCheckKeepsMargin() {
        assertTrue(hasEnoughSpace(free = 1_000_000, needed = 100_000))
        assertFalse(hasEnoughSpace(free = 100_000, needed = 100_000))
        assertTrue(hasEnoughSpace(free = 0, needed = 0))
    }
}
