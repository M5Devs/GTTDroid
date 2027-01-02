/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.Context
import android.content.pm.PackageManager
import android.os.Looper
import android.util.Log
import com.m5dev.gttdroid.BuildConfig
import com.m5dev.gttdroid.domain.ApkAttempt
import com.m5dev.gttdroid.domain.ApkChoice
import com.m5dev.gttdroid.domain.ApkStations
import com.m5dev.gttdroid.domain.ObbStationHit
import java.io.File

/** One APK of the game: `base.apk` or a split. */
data class GameArchive(val path: String, val bytes: Long) {
    val name: String get() = path.substringAfterLast('/')
}

/**
 * The installed game package: `base.apk` plus every `splitSourceDirs` entry.
 *
 * A GTA: SA "AIO" build (2.11.277 and later on some stores) ships without
 * `main.*.obb`: the audio, station archives included, sits in the APK's own
 * ZIP. An APK is a STORE/DEFLATE ZIP like an OBB, so the same byte-range
 * window reads it — the 2.46 GB file is never copied or extracted.
 */
data class GameInstall(val archives: List<GameArchive>) {
    val base: GameArchive? get() = archives.firstOrNull()

    val totalBytes: Long get() = archives.sumOf { it.bytes }

    /**
     * Large enough that the assets must be bundled with the app instead of an
     * OBB. 500 MB is far above the ~90 MB of a plain GTA: SA shell and far
     * below any build that carries the 2 GB of audio.
     */
    val aio: Boolean get() = totalBytes >= AIO_MIN_BYTES

    val label: String get() = base?.name ?: archives.firstOrNull()?.name ?: "apk"

    companion object {
        const val AIO_MIN_BYTES = 500L * 1024L * 1024L
    }
}

/**
 * Reads the package paths from `PackageManager`. Call on [kotlinx.coroutines.Dispatchers.IO]
 * only: it is a binder round-trip, and the sizes below hit the filesystem.
 */
object GameApk {
    private const val TAG = "GTTDroid/GameApk"
    private const val CACHE_MS = 60_000L

    @Volatile
    private var cached: Pair<Long, GameInstall?>? = null

    fun install(context: Context, fresh: Boolean = false): GameInstall? {
        if (BuildConfig.DEBUG && Looper.myLooper() == Looper.getMainLooper()) {
            Log.w(TAG, "install() on the main thread", Throwable("package manager"))
        }
        val now = System.currentTimeMillis()
        cached?.let { (at, value) ->
            if (!fresh && now - at < CACHE_MS) return value
        }
        val value = query(context)
        cached = now to value
        return value
    }

    /** Last answer without touching the package manager; null when unknown. */
    fun peek(): GameInstall? = cached?.second

    /**
     * Why the last [install] came back null, in one line, or null when the game
     * was found. `NameNotFoundException` is the interesting case: since Android
     * 11 the package manager also throws it for an app the caller cannot see,
     * so the line has to name both possibilities instead of saying "missing".
     */
    @Volatile
    var refusal: String? = null
        private set

    fun invalidate() {
        cached = null
    }

    private fun query(context: Context): GameInstall? {
        val info = try {
            context.packageManager.getApplicationInfo(GamePaths.PACKAGE, 0)
        } catch (error: PackageManager.NameNotFoundException) {
            val line = "${GamePaths.PACKAGE}: the package manager has no record " +
                "of it - not installed, or installed under another id (a " +
                "cloned/repacked build). <queries> in the manifest is what " +
                "makes an installed app visible on Android 11+."
            refusal = line
            Log.w(TAG, line)
            return null
        } catch (error: Throwable) {
            val line = "${GamePaths.PACKAGE}: the package manager failed: " +
                (error.message ?: error.javaClass.simpleName)
            refusal = line
            Log.w(TAG, line, error)
            return null
        }
        val paths = LinkedHashSet<String>()
        info.sourceDir?.takeIf { it.isNotBlank() }?.let(paths::add)
        info.splitSourceDirs?.filter { it.isNotBlank() }?.forEach(paths::add)
        if (paths.isEmpty()) {
            val line = "${GamePaths.PACKAGE}: installed, but it reports no APK path"
            refusal = line
            Log.w(TAG, line)
            return null
        }
        refusal = null
        return GameInstall(paths.map { GameArchive(it, File(it).length()) })
    }

    /**
     * Looks for `<code>.osw` in every archive and returns the first entry that
     * can be streamed (STORE). Returns the notes when nothing qualifies, so the
     * caller can say *why* — a DEFLATE asset is not a missing one.
     */
    fun probeStation(
        install: GameInstall,
        code: String,
        find: (GameArchive) -> ObbStationHit?,
    ): ApkChoice {
        val attempts = install.archives.map { ApkAttempt(it, find(it)) }
        return ApkStations.choose(attempts)
    }
}
