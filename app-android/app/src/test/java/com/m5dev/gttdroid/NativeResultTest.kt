/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.native.GttError
import com.m5dev.gttdroid.native.GttNativeException
import com.m5dev.gttdroid.native.GttResult
import com.m5dev.gttdroid.native.runGtt
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class NativeResultTest {
    @Test
    fun statusNamesAreStable() {
        assertEquals("GTT_OK", GttError.codeName(0))
        assertEquals("GTT_ERR_ENCRYPTED", GttError.codeName(9))
        assertEquals("GTT_ERR_CANCELLED", GttError.codeName(18))
        assertEquals("GTT_ERR_UNKNOWN", GttError.codeName(999))
    }

    @Test
    fun runGttWrapsNativeFailures() {
        val result = runGtt<Int> { throw GttNativeException(10, 4096, "zip64") }
        assertTrue(result is GttResult.Err)
        val error = (result as GttResult.Err).error
        assertEquals(10, error.code)
        assertEquals("GTT_ERR_ZIP64", error.name)
        assertEquals(4096L, error.offset)
        assertEquals("zip64", error.message)
    }

    @Test
    fun runGttKeepsValues() {
        val result = runGtt { 42 }
        assertTrue(result is GttResult.Ok)
        assertEquals(42, (result as GttResult.Ok).value)
    }
}
