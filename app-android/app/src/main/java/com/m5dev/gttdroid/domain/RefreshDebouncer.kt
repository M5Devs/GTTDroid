/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/**
 * Collapses a burst of refresh requests into one probe.
 *
 * Resuming the screen, a Shizuku binder event, a permission result and a
 * folder picker can all land within a few hundred milliseconds; each probe
 * costs a `mkdirs`, a one-byte write and — on the Shizuku path — a spawned
 * shell, which is what made the UI feel sluggish once Shizuku came alive.
 *
 * [request] cancels the run still waiting and schedules a new one [windowMs]
 * later; [requestNow] skips the wait for an explicit "Refresh" tap. A run is
 * cancelled even mid-flight, so a stale probe can never overwrite a newer one.
 */
class RefreshDebouncer(
    private val scope: CoroutineScope,
    private val windowMs: Long = DEFAULT_WINDOW_MS,
    private val onRefresh: suspend () -> Unit,
) {
    private var job: Job? = null

    @Synchronized
    fun request() {
        schedule(immediate = false)
    }

    @Synchronized
    fun requestNow() {
        schedule(immediate = true)
    }

    @Synchronized
    fun cancel() {
        job?.cancel()
        job = null
    }

    private fun schedule(immediate: Boolean) {
        job?.cancel()
        job = scope.launch {
            if (!immediate) delay(windowMs)
            onRefresh()
        }
    }

    companion object {
        const val DEFAULT_WINDOW_MS = 250L
    }
}
