/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.native

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.withContext
import kotlin.coroutines.coroutineContext

/**
 * Runs [block] on Dispatchers.IO with a native operation handle. Cancelling the
 * coroutine sets the native cancel flag, which makes the fd stream abort with
 * GTT_ERR_CANCELLED at the next read/write.
 */
suspend fun <T> withNativeOp(block: (Long) -> T): T = withContext(Dispatchers.IO) {
    val op = GttNative.opCreate()
    val job = coroutineContext[Job]
    val registration = job?.invokeOnCompletion { cause ->
        if (cause is CancellationException) {
            GttNative.opCancel(op)
        }
    }
    try {
        block(op)
    } finally {
        registration?.dispose()
        GttNative.opDestroy(op)
    }
}
