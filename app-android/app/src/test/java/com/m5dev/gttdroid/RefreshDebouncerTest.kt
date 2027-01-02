/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.RefreshDebouncer
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest
import org.junit.Assert.assertEquals
import org.junit.Test

/**
 * The A73 felt sluggish once Shizuku connected because every resume, binder
 * event and permission result spawned `sh -c true` again. The debouncer turns
 * a burst into one probe, and an explicit Refresh still runs at once.
 */
@OptIn(ExperimentalCoroutinesApi::class)
class RefreshDebouncerTest {
    @Test
    fun aBurstOfRequestsCostsOneProbe() = runTest {
        var runs = 0
        val debouncer = RefreshDebouncer(this@runTest, windowMs = 250L) { runs++ }

        debouncer.request()
        debouncer.request()
        debouncer.request()
        advanceTimeBy(100)
        runCurrent()
        assertEquals("nothing has run yet", 0, runs)

        advanceTimeBy(200)
        runCurrent()
        assertEquals(1, runs)
    }

    @Test
    fun aLaterBurstDoesNotReuseThePreviousRun() = runTest {
        var runs = 0
        val debouncer = RefreshDebouncer(this@runTest, windowMs = 250L) { runs++ }

        debouncer.request()
        advanceTimeBy(300)
        runCurrent()
        assertEquals(1, runs)

        debouncer.request()
        advanceTimeBy(300)
        runCurrent()
        assertEquals(2, runs)
    }

    @Test
    fun anExplicitRefreshSkipsTheWindow() = runTest {
        var runs = 0
        val debouncer = RefreshDebouncer(this@runTest, windowMs = 250L) { runs++ }

        debouncer.requestNow()
        runCurrent()
        assertEquals(1, runs)
    }

    @Test
    fun anExplicitRefreshCancelsThePendingOne() = runTest {
        var runs = 0
        val debouncer = RefreshDebouncer(this@runTest, windowMs = 250L) { runs++ }

        debouncer.request()
        debouncer.requestNow()
        advanceTimeBy(500)
        runCurrent()
        assertEquals("the debounced run was dropped, not queued", 1, runs)
    }

    @Test
    fun cancelDropsThePendingRun() = runTest {
        var runs = 0
        val debouncer = RefreshDebouncer(this@runTest, windowMs = 250L) { runs++ }

        debouncer.request()
        debouncer.cancel()
        advanceTimeBy(500)
        runCurrent()
        assertEquals(0, runs)
    }
}
