/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.native

/** Thrown by the JNI bridge; [code] is the stable gtt_status value. */
class GttNativeException(
    val code: Int,
    val offset: Long,
    message: String,
) : RuntimeException(message)

/** Receives throttled byte counts for long native operations. */
fun interface ProgressListener {
    fun onProgress(done: Long, total: Long)
}

/**
 * Direct JNI surface. Everything takes file descriptors (SAF or plain files)
 * and an operation handle from [opCreate] so work can be cancelled; no file is
 * ever loaded into memory by the app.
 */
object GttNative {
    init {
        System.loadLibrary("gttdroid")
    }

    external fun version(): String

    external fun opCreate(): Long
    external fun opCancel(op: Long)
    external fun opDestroy(op: Long)

    external fun zipList(fd: Int, op: Long): Array<Array<String>>

    external fun zipReplace(
        fd: Int,
        entry: String,
        srcFd: Int,
        size: Long,
        op: Long,
        listener: ProgressListener?,
    ): LongArray

    external fun zipExtract(
        fd: Int,
        entry: String,
        outFd: Int,
        op: Long,
        listener: ProgressListener?,
    ): Long

    /** Returns [reclaimedBytes, outputSize]. */
    external fun zipCompact(
        fd: Int,
        outFd: Int,
        op: Long,
        listener: ProgressListener?,
    ): LongArray

    /** Returns [layout, declaredCount, parsedCount, oswSize]. */
    external fun oswInfo(fd: Int, idxFd: Int, op: Long): LongArray

    external fun oswList(fd: Int, idxFd: Int, op: Long): Array<Array<String>>

    /** Returns lines: count=, bytes=, warning=... */
    external fun oswPackDir(
        srcDir: String,
        oswFd: Int,
        idxFd: Int,
        op: Long,
        listener: ProgressListener?,
    ): Array<String>

    /**
     * Rebuilds a station archive: entries >= [minSize] are replaced
     * round-robin by the tracks in [tracksDir], smaller ones are kept.
     * Pass [idxFd] = -1 for a vanilla OBB archive without an .idx.
     * Returns lines: replaced=, entries=, bytes=, warning=...
     */
    external fun oswRebuild(
        fd: Int,
        idxFd: Int,
        tracksDir: String,
        oswFd: Int,
        outIdxFd: Int,
        minSize: Long,
        stripId3: Boolean,
        op: Long,
        listener: ProgressListener?,
    ): Array<String>

    /** Returns [unpackedCount, totalBytes]. */
    external fun oswUnpack(
        fd: Int,
        idxFd: Int,
        dstDir: String,
        overwrite: Boolean,
        op: Long,
        listener: ProgressListener?,
    ): LongArray

    /** Returns "kind|channels|sampleRate|bitrate|hasId3|isVbr|hasFrame". */
    external fun audioProbe(fd: Int, name: String): String

    external fun radioWriteConfig(
        path: String,
        stationName: String,
        folder: String,
        icon: String,
        volume: Int,
        shuffle: Boolean,
        playbackMode: String,
        mode: String,
        enabled: Boolean,
        autostart: Boolean,
        recursive: Boolean,
    )

    /** Returns key/value pairs. */
    external fun radioReadConfig(path: String): Array<String>

    /** Returns lines: T|path|size, W|message, E|error. */
    external fun radioScan(folder: String, recursive: Boolean): Array<String>

    /**
     * Diffs the folder against the manifest at [manifestPath].
     * Returns changed=/baseline=/added=/removed=/modified= counters, A|/R|/M|
     * names, T|path|size tracks, W| warnings and E| errors. When
     * [writeManifest] is true the current snapshot is stored (used after a
     * successful pack so the next diff starts from the synced state).
     */
    external fun radioRescan(
        folder: String,
        manifestPath: String,
        recursive: Boolean,
        writeManifest: Boolean,
    ): Array<String>
}
