/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

/**
 * What the user sees per track. ID3 tags are stripped while packing, so a
 * tagged MP3 is "auto cleaned", never an error: red is reserved for files the
 * decoder cannot use at all.
 */
enum class TrackState {
    READY,
    AUTO_CLEANED,
    UNREADABLE,
}

fun trackState(probe: AudioProbe?): TrackState {
    if (probe == null || probe.kind == 0) return TrackState.UNREADABLE
    if (probe.kind == 2) return TrackState.READY
    return when {
        !probe.hasFrame -> TrackState.UNREADABLE
        probe.hasId3 -> TrackState.AUTO_CLEANED
        else -> TrackState.READY
    }
}
