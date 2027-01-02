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
    if (probe == null) return TrackState.UNREADABLE
    if (probe.isWav) return TrackState.READY
    /* Anything else (M4A, WebM, Ogg, FLAC, raw ADTS) is not installable. */
    if (!probe.isMp3) return TrackState.UNREADABLE
    return when {
        !probe.hasFrame -> TrackState.UNREADABLE
        probe.hasId3 -> TrackState.AUTO_CLEANED
        else -> TrackState.READY
    }
}

/**
 * The one thing the user has to do about an unreadable track, or null when
 * the file is fine. A wrong container and a broken MP3 need different advice,
 * so they are not collapsed into "Unreadable file".
 */
fun AudioProbe?.problem(fileName: String): AudioIssue? {
    if (this == null) return AudioIssue.NOT_AUDIO
    return issues(fileName).firstOrNull { it != AudioIssue.VBR }
}
