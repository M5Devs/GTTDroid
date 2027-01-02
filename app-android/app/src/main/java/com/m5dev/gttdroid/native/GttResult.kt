/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.native

/** Kotlin view of a gtt_status failure. */
data class GttError(
    val code: Int,
    val offset: Long,
    val message: String,
) {
    val name: String get() = codeName(code)

    companion object {
        fun from(exception: GttNativeException): GttError = GttError(
            code = exception.code,
            offset = exception.offset,
            message = exception.message.orEmpty(),
        )

        /** Mirrors gtt_status_name() in gtt-core (stable across releases). */
        fun codeName(code: Int): String = when (code) {
            0 -> "GTT_OK"
            1 -> "GTT_ERR_INVALID_ARGUMENT"
            2 -> "GTT_ERR_IO"
            3 -> "GTT_ERR_OUT_OF_MEMORY"
            4 -> "GTT_ERR_NOT_FOUND"
            5 -> "GTT_ERR_EXISTS"
            6 -> "GTT_ERR_FORMAT"
            7 -> "GTT_ERR_TRUNCATED"
            8 -> "GTT_ERR_UNSUPPORTED"
            9 -> "GTT_ERR_ENCRYPTED"
            10 -> "GTT_ERR_ZIP64"
            11 -> "GTT_ERR_COMPRESSED"
            12 -> "GTT_ERR_MULTI_DISK"
            13 -> "GTT_ERR_TOO_LARGE"
            14 -> "GTT_ERR_RANGE"
            15 -> "GTT_ERR_CRC"
            16 -> "GTT_ERR_BUFFER_TOO_SMALL"
            17 -> "GTT_ERR_NAME"
            18 -> "GTT_ERR_CANCELLED"
            19 -> "GTT_ERR_NO_SPACE"
            else -> "GTT_ERR_UNKNOWN"
        }
    }
}

sealed class GttResult<out T> {
    data class Ok<T>(val value: T) : GttResult<T>()
    data class Err(val error: GttError) : GttResult<Nothing>()
}

inline fun <T> runGtt(block: () -> T): GttResult<T> = try {
    GttResult.Ok(block())
} catch (exception: GttNativeException) {
    GttResult.Err(GttError.from(exception))
} catch (exception: Throwable) {
    /* A missing symbol or a broken descriptor must surface as a message, not
     * as an UnsatisfiedLinkError that kills the process. */
    com.m5dev.gttdroid.data.ErrorCenter.report("Native call", exception)
    GttResult.Err(GttError(-1, 0, com.m5dev.gttdroid.data.ErrorCenter.describe(exception)))
}
