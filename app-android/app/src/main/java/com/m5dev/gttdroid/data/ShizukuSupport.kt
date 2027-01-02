/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Shizuku is strictly optional and only used on Android 11+ to reach
 * Android/data. Only the official client API is linked; the Shizuku app itself
 * is never bundled and must be installed by the user.
 */

package com.m5dev.gttdroid.data

import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import com.m5dev.gttdroid.BuildConfig
import java.io.File

enum class ShizukuState {
    NOT_NEEDED,
    NOT_INSTALLED,
    NOT_RUNNING,
    PERMISSION_NEEDED,
    READY,
}

/** Something that changes whether Shizuku can be used right now. */
enum class ShizukuEvent {
    BINDER_RECEIVED,
    BINDER_DEAD,
    PERMISSION_GRANTED,
    PERMISSION_DENIED,
}

/**
 * The three independent things that decide [ShizukuState], recorded separately
 * so diagnostics can say *which* one failed: the binder never arrived
 * (`ping=false`), the permission was refused (`permission=denied`), or the
 * client API has no shell bridge (`shell=false` while everything else is ok).
 */
data class ShizukuProbe(
    val installed: Boolean = false,
    val ping: Boolean = false,
    val permission: Permission = Permission.UNKNOWN,
    val shell: Boolean = false,
    val uid: Int = -1,
) {
    enum class Permission { GRANTED, DENIED, UNKNOWN }

    fun describe(): String = buildString {
        append("installed=$installed ping=$ping permission=")
        append(permission.name.lowercase())
        append(" shell=$shell")
        if (uid >= 0) append(" uid=$uid")
    }
}

object ShizukuSupport {
    const val PACKAGE = "moe.shizuku.privileged.api"
    const val RELEASES_URL = "https://github.com/RikkaApps/Shizuku/releases/latest"

    private const val TAG = "GTTDroid/Shizuku"

    /**
     * The lowest API where Shizuku may be used at all. Android 11+ needs it to
     * reach `Android/data`; on Android 10 it is the fallback for ROMs (ColorOS
     * among them) that block the write anyway. Below this the app runs with no
     * Shizuku class loaded - [ShizukuBridge] is never touched.
     */
    const val MIN_SDK = 29

    /** Android 11+ cannot write Android/data at all, so Shizuku is required. */
    fun needed(sdkInt: Int): Boolean = sdkInt >= 30

    /**
     * Shizuku also runs on Android 10, where it is only a fallback for ROMs
     * (ColorOS among them) that block Android/data despite the permission.
     */
    fun supported(sdkInt: Int): Boolean = sdkInt >= MIN_SDK

    fun isInstalled(context: Context): Boolean = try {
        context.packageManager.getPackageInfo(PACKAGE, 0)
        true
    } catch (error: PackageManager.NameNotFoundException) {
        false
    }

    /**
     * Binder, permission and shell, each probed once. Cheap when nothing is
     * installed; one remote call plus one `sh -c true` when it is.
     */
    fun probe(context: Context): ShizukuProbe {
        warnIfMainThread("probe")
        /* Spelled as an API-29 comparison so lint (and the reader) can see that
         * nothing below it may touch ShizukuBridge. */
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return ShizukuProbe()
        if (!isInstalled(context)) return ShizukuProbe(installed = false)
        val ping = try {
            ShizukuBridge.pingBinder()
        } catch (error: Throwable) {
            Log.w(TAG, "pingBinder threw ${error.javaClass.simpleName}", error)
            false
        }
        if (!ping) {
            val probe = ShizukuProbe(installed = true, ping = false)
            Log.i(TAG, "probe ${probe.describe()} (binder not received)")
            return probe
        }
        val permission = try {
            when {
                ShizukuBridge.isPreV11() -> ShizukuProbe.Permission.GRANTED
                ShizukuBridge.checkSelfPermission() == PackageManager.PERMISSION_GRANTED ->
                    ShizukuProbe.Permission.GRANTED
                else -> ShizukuProbe.Permission.DENIED
            }
        } catch (error: Throwable) {
            Log.w(TAG, "checkSelfPermission threw ${error.javaClass.simpleName}", error)
            ShizukuProbe.Permission.UNKNOWN
        }
        val uid = ShizukuBridge.uid()
        val shell = permission == ShizukuProbe.Permission.GRANTED && shellReady()
        val probe = ShizukuProbe(true, true, permission, shell, uid)
        Log.i(TAG, "probe ${probe.describe()}")
        return probe
    }

    /** [ShizukuState] for a probe that was already taken. */
    fun stateOf(probe: ShizukuProbe, sdkInt: Int): ShizukuState = when {
        sdkInt < MIN_SDK -> ShizukuState.NOT_NEEDED
        !probe.installed -> if (needed(sdkInt)) ShizukuState.NOT_INSTALLED else ShizukuState.NOT_NEEDED
        !probe.ping -> ShizukuState.NOT_RUNNING
        probe.permission == ShizukuProbe.Permission.GRANTED -> ShizukuState.READY
        else -> ShizukuState.PERMISSION_NEEDED
    }

    fun state(context: Context): ShizukuState {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return ShizukuState.NOT_NEEDED
        return stateOf(probe(context), Build.VERSION.SDK_INT)
    }

    /* ---------------------------------------------------------------- events */

    private val mainHandler: Handler by lazy { Handler(Looper.getMainLooper()) }
    private var watcher: ((ShizukuEvent) -> Unit)? = null
    private var watching = false

    /**
     * Registers the sticky binder-received, binder-dead and permission-result
     * listeners; [onEvent] runs on the main thread for every one of them.
     * Idempotent, so a screen may call it from `init` and again on resume.
     *
     * The guard is [MIN_SDK] (29) rather than `R`: Shizuku is also a supported
     * fallback on Android 10, and the listeners are client-side API with no
     * platform requirement of their own.
     */
    @Synchronized
    fun startWatching(onEvent: (ShizukuEvent) -> Unit) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return
        watcher = onEvent
        if (watching) return
        watching = try {
            ShizukuBridge.watch { event -> dispatch(event) }
            Log.i(TAG, "watching binder/permission events")
            true
        } catch (error: Throwable) {
            Log.w(TAG, "cannot register Shizuku listeners", error)
            false
        }
    }

    /** Removes the listeners. Safe to call when nothing was registered. */
    @Synchronized
    fun stopWatching() {
        watcher = null
        if (!watching) return
        watching = false
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return
        runCatching { ShizukuBridge.unwatch() }
            .onFailure { Log.w(TAG, "cannot remove Shizuku listeners", it) }
        Log.i(TAG, "stopped watching")
    }

    private fun dispatch(event: ShizukuEvent) {
        /* A binder that came or went invalidates the cached shell answer. */
        if (event != ShizukuEvent.PERMISSION_DENIED && event != ShizukuEvent.PERMISSION_GRANTED) {
            shellProbe = null
        }
        Log.i(TAG, "event=$event")
        val callback = watcher ?: return
        if (Looper.myLooper() == Looper.getMainLooper()) {
            callback(event)
        } else {
            mainHandler.post { callback(event) }
        }
    }

    /** Drops the cached shell answer so the next probe really runs `true`. */
    fun resetProbe() {
        shellProbe = null
    }

    /**
     * Storage and Shizuku probing belongs on Dispatchers.IO. This is a cheap
     * tripwire, not a policy: a debug build logs the stack the first time a
     * call slips through on the main thread.
     */
    private fun warnIfMainThread(what: String) {
        if (!BuildConfig.DEBUG) return
        if (Looper.myLooper() != Looper.getMainLooper()) return
        Log.w(TAG, "$what ran on the main thread", Throwable("main-thread probe"))
    }

    /* ------------------------------------------------------------- permission */

    fun requestPermission(): Boolean {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return false
        return try {
            ShizukuBridge.requestPermission(0)
            true
        } catch (error: Throwable) {
            Log.w(TAG, "requestPermission threw ${error.javaClass.simpleName}", error)
            false
        }
    }

    /** "Deny and don't ask again": asking again does nothing, use the app page. */
    fun permissionPermanentlyDenied(): Boolean {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return false
        return try {
            ShizukuBridge.shouldShowRequestPermissionRationale()
        } catch (error: Throwable) {
            false
        }
    }

    /* ------------------------------------------------------------------- links */

    fun openInstallPage(context: Context) {
        openUrl(context, RELEASES_URL)
    }

    fun openUrl(context: Context, url: String) {
        val intent = Intent(Intent.ACTION_VIEW, Uri.parse(url))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        runCatching { context.startActivity(intent) }
    }

    /* ------------------------------------------------------------------- shell */

    /** Runs a shell command through Shizuku; returns the exit code or -1. */
    fun runShell(vararg command: String): Int {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return -1
        val method = ShizukuBridge.newProcess ?: return -1
        return try {
            val process = method.invoke(
                null,
                arrayOf("sh", "-c", command.joinToString(" ")),
                null,
                null,
            ) as Process
            process.waitFor()
        } catch (error: Throwable) {
            -1
        }
    }

    /* Single-quoted so paths with spaces survive `sh -c`. */
    private fun quote(value: String): String = "'" + value.replace("'", "'\\''") + "'"

    /** Like [runShell] but every argument is quoted for the shell. */
    fun runShellQuoted(vararg args: String): Int =
        runShell(args.joinToString(" ") { quote(it) })

    @Volatile
    private var shellProbe: Boolean? = null

    /**
     * True when the shell bridge really answers. Shizuku can report READY while
     * the client API exposes no process method; callers must not promise a
     * Shizuku write before this returns true.
     *
     * Both answers are cached: spawning `sh -c true` through Shizuku costs a
     * process, and every resume used to pay for it. The cache is dropped only
     * by [resetProbe] (explicit Refresh), a binder event or a permission
     * change, which is exactly when the answer can differ.
     */
    fun shellReady(): Boolean {
        shellProbe?.let { return it }
        val ok = runShell("true") == 0
        shellProbe = ok
        return ok
    }

    fun canWriteDir(dir: String): Boolean =
        shellReady() && runShellQuoted("test", "-w", dir) == 0

    /**
     * Copies [source] to [destination] through the shell and checks the result.
     * Returns null on success, or a sentence describing the first failure.
     */
    fun copyFileVerified(source: String, destination: String): String? {
        if (!shellReady()) return "Shizuku shell is not available"
        val dir = File(destination).parent ?: return "no parent folder for $destination"
        if (runShellQuoted("mkdir", "-p", dir) != 0) return "mkdir -p failed for $dir"
        if (runShellQuoted("cp", "-f", source, destination) != 0) {
            return "cp failed: $source -> $destination"
        }
        runShellQuoted("chmod", "644", destination)
        return if (runShellQuoted("test", "-f", destination) == 0) {
            null
        } else {
            "copy reported success but $destination is missing"
        }
    }

    fun removeFile(path: String): Boolean =
        shellReady() && runShellQuoted("rm", "-f", path) == 0

    /** Recursively copies a directory through Shizuku. */
    fun copyDir(source: String, destination: String): Boolean {
        if (runShell("mkdir", "-p", destination) != 0) return false
        return runShell("cp", "-rf", "$source/.", "$destination/") == 0
    }

    /**
     * Copies [source] to [destination] (a path under Android/data) using
     * Shizuku. Returns true when the copy succeeded.
     */
    fun copyFile(source: String, destination: String): Boolean {
        val dir = File(destination).parent ?: return false
        if (runShell("mkdir", "-p", dir) != 0) return false
        if (runShell("cp", "-f", source, destination) != 0) return false
        runShell("chmod", "644", destination)
        return File(destination).exists() || runShell("test", "-f", destination) == 0
    }
}
