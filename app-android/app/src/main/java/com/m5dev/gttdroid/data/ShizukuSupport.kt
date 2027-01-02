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
import com.m5dev.gttdroid.domain.ShellStream
import com.m5dev.gttdroid.domain.ShizukuShell
import java.io.File
import java.io.InputStream
import java.io.OutputStream
import java.util.concurrent.TimeUnit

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

    /**
     * Exit code plus what the shell said. "cp failed" cost a device round trip;
     * a report now carries `exit=1: Permission denied` instead.
     */
    data class ShellResult(
        val exit: Int,
        val stdout: String = "",
        val stderr: String = "",
    ) {
        val ok: Boolean get() = exit == 0

        /** One line, banner/Technical-details sized. */
        fun describe(): String {
            if (ok) return "exit=0"
            val reason = stderr.trim().lineSequence().lastOrNull { it.isNotBlank() }
            return if (reason == null) "exit=$exit" else "exit=$exit: ${reason.take(300)}"
        }
    }

    /** Long enough for a 60 MB station over the binder, short enough to notice. */
    private const val SHELL_TIMEOUT_MS = 180_000L

    /** Enough of a reason to recognise the failure, never a whole log. */
    private const val TAIL_LIMIT = 8192

    /**
     * Runs [command] through Shizuku and keeps a bounded copy of its output.
     *
     * Streams are plumbed by hand rather than with `redirectErrorStream` so a
     * failure keeps `stderr` and `stdout` apart: `cat` uses stdout as payload,
     * everything else uses it as text.
     */
    private fun spawn(
        command: String,
        onStdin: ((OutputStream) -> Unit)? = null,
        onStdout: ((InputStream) -> Unit)? = null,
    ): ShellResult {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            return ShellResult(-1, stderr = "Shizuku needs Android 10 (API 29)")
        }
        val method = ShizukuBridge.newProcess
            ?: return ShellResult(-1, stderr = "this Shizuku build exposes no shell")
        val process = try {
            method.invoke(null, arrayOf("sh", "-c", command), null, null) as Process
        } catch (error: Throwable) {
            return ShellResult(-1, stderr = "cannot spawn sh: ${error.message}")
        }
        val errorText = StringBuilder()
        /* Drained on its own thread: a full stderr pipe would block `sh`. */
        val errorThread = Thread { drain(process.errorStream, errorText) }.apply {
            isDaemon = true
            name = "shizuku-stderr"
            start()
        }
        val outText = StringBuilder()
        try {
            if (onStdin != null) {
                /* Closes the pipe, and with it `cat`'s stdin, before waitFor. */
                process.outputStream.use(onStdin)
            } else {
                process.outputStream.close()
            }
            if (onStdout != null) {
                onStdout(process.inputStream)
            } else {
                drain(process.inputStream, outText)
            }
            if (!process.waitFor(SHELL_TIMEOUT_MS, TimeUnit.MILLISECONDS)) {
                process.destroy()
                return ShellResult(-1, errorText.toString() + "\ntimed out after ${SHELL_TIMEOUT_MS / 1000}s")
            }
            errorThread.join(1_000)
            return ShellResult(process.exitValue(), outText.toString(), errorText.toString())
        } catch (error: Throwable) {
            process.destroy()
            val note = "transfer failed: ${error.javaClass.simpleName}: ${error.message}"
            Log.w(TAG, "$note; shell said: ${errorText.toString().trim()}", error)
            return ShellResult(-1, outText.toString(), "$note\n$errorText")
        }
    }

    /** Reads [input] to the end, keeping at most [TAIL_LIMIT] characters. */
    private fun drain(input: InputStream, into: StringBuilder) {
        try {
            input.buffered().use { stream ->
                val buffer = ByteArray(4096)
                while (true) {
                    val read = stream.read(buffer)
                    if (read < 0) return
                    if (into.length < TAIL_LIMIT) {
                        into.append(String(buffer, 0, minOf(read, TAIL_LIMIT - into.length)))
                    }
                }
            }
        } catch (error: Throwable) {
            /* The pipe closes when `sh` exits; that is not a failure. */
        }
    }

    /** A short command whose stdout is text: `test`, `wc -c`, `rm`. */
    fun runText(command: String): ShellResult = spawn(command)

    /**
     * Streams a file this app can read into [destination] through stdin.
     *
     * This is the whole point of the rewrite: Shizuku is uid 2000 and cannot
     * open `/data/user/0/<this app>/…`, so the bytes come from our own reader
     * and the shell only ever sees its own stdin. The shell writes `dst.tmp`
     * and renames it, so a broken transfer cannot leave half a station.
     */
    fun writeFile(
        source: File,
        destination: String,
        onBytes: ((Long) -> Unit)? = null,
    ): ShellResult {
        if (!source.isFile) return ShellResult(-1, stderr = "no such source: ${source.path}")
        val result = spawn(ShizukuShell.sink(destination), onStdin = { sink ->
            source.inputStream().buffered().use { input ->
                ShellStream.pump(input, sink, ShizukuShell.CHUNK_BYTES, onBytes)
            }
        })
        /* `cat > tmp` may have written part of it before the shell died. */
        if (!result.ok) spawn(ShizukuShell.dropTemp(destination))
        return result
    }

    /** Streams a shell-side file into [destination], a file we own. */
    fun readFile(source: String, destination: File): ShellResult {
        destination.parentFile?.mkdirs()
        val result = spawn(ShizukuShell.source(source), onStdout = { input ->
            destination.outputStream().buffered().use { out ->
                ShellStream.pump(input, out)
            }
        })
        if (!result.ok) destination.delete()
        return result
    }

    fun isFile(path: String): Boolean = shellReady() && spawn(ShizukuShell.isFile(path)).ok

    fun isDir(path: String): Boolean = shellReady() && spawn(ShizukuShell.isDir(path)).ok

    /** `wc -c`, so a landed file is proven whole without reading it back. */
    fun fileSize(path: String): Long? {
        if (!shellReady()) return null
        val result = spawn(ShizukuShell.size(path))
        return if (result.ok) ShizukuShell.parseSize(result.stdout) else null
    }

    fun removeFile(path: String): Boolean =
        shellReady() && spawn(ShizukuShell.removeFile(path)).ok

    /**
     * Copies every file under [source] into [destination] through stdin, one
     * streamed file at a time — `cp -r` cannot read our cache either.
     */
    fun copyTree(source: File, destination: String): ShellResult {
        val files = source.walkTopDown().filter { it.isFile }.toList()
        if (files.isEmpty()) return ShellResult(-1, stderr = "nothing to copy in ${source.path}")
        for (file in files) {
            val relative = file.relativeTo(source).invariantSeparatorsPath
            val result = writeFile(file, "$destination/$relative")
            if (!result.ok) return ShellResult(result.exit, stderr = "$relative: ${result.describe()}")
        }
        return ShellResult(0)
    }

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
        val ok = spawn("true").ok
        shellProbe = ok
        return ok
    }

    fun canWriteDir(dir: String): Boolean =
        shellReady() && spawn("test -w ${ShizukuShell.quote(dir)}").ok
}
