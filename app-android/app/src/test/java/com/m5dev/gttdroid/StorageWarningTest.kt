/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.LOW_STORAGE_BYTES
import com.m5dev.gttdroid.domain.isLowStorage
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class StorageWarningTest {
    @Test
    fun oppoTestPhoneWithOnePointFourGigabytesIsLow() {
        assertTrue(isLowStorage(1_400_000_000L))
        assertTrue(isLowStorage(512L * 1024 * 1024))
    }

    @Test
    fun justBelowTwoGigabytesIsLow() {
        assertTrue(isLowStorage(LOW_STORAGE_BYTES - 1))
    }

    @Test
    fun twoGigabytesAndAboveIsNotLow() {
        assertFalse(isLowStorage(LOW_STORAGE_BYTES))
        assertFalse(isLowStorage(LOW_STORAGE_BYTES + 1))
    }

    @Test
    fun unknownFreeSpaceDoesNotWarn() {
        assertFalse(isLowStorage(-1))
        assertFalse(isLowStorage(0))
    }
}
