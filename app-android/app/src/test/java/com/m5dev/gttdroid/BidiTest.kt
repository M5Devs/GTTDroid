/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.LRI
import com.m5dev.gttdroid.domain.PDI
import com.m5dev.gttdroid.domain.ltr
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class BidiTest {
    @Test
    fun pathIsWrappedInIsolates() {
        val wrapped = ltr("/storage/emulated/0/Android/data/com.rockstargames.gtasa")
        assertEquals("\u2066", wrapped.substring(0, 1))
        assertEquals("\u2069", wrapped.substring(wrapped.length - 1))
        assertEquals("/storage/emulated/0/Android/data/com.rockstargames.gtasa", wrapped.substring(1, wrapped.length - 1))
    }

    @Test
    fun constantsMatchUnicodeIsolates() {
        assertEquals("\u2066", LRI)
        assertEquals("\u2069", PDI)
    }

    @Test
    fun sizesKeepUnitsAfterTheNumber() {
        val wrapped = ltr("1.4 GB")
        assertTrue(wrapped.contains("1.4 GB"))
        assertEquals("1.4 GB", wrapped.substring(1, wrapped.length - 1))
    }
}
