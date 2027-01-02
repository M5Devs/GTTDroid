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
import android.os.ParcelFileDescriptor
import rikka.shizuku.Shizuku
import java.io.File

enum class ShizukuState {
    NOT_NEEDED,
    NOT_INSTALLED,
    NOT_RUNNING,
    PERMISSION_NEEDED,
    READY,
}

object ShizukuSupport {
    const val PACKAGE = "moe.shizuku.privileged.api"
    const val RELEASES_URL = "https://github.com/RikkaApps/Shizuku/releases/latest"

    /** Android 11+ cannot write Android/data at all, so Shizuku is required. */
    fun needed(sdkInt: Int): Boolean = sdkInt >= 30

    /**
     * Shizuku also runs on Android 10, where it is only a fallback for ROMs
     * (ColorOS among them) that block Android/data despite the permission.
     */
    fun supported(sdkInt: Int): Boolean = sdkInt >= 29

    fun state(context: Context): ShizukuState {
        val sdk = Build.VERSION.SDK_INT
        if (!supported(sdk)) return ShizukuState.NOT_NEEDED
        if (!isInstalled(context)) {
            /* Only advertise the install on Android 11+, where nothing else works. */
            return if (needed(sdk)) ShizukuState.NOT_INSTALLED else ShizukuState.NOT_NEEDED
        }
        val running = try {
            Shizuku.pingBinder()
        } catch (error: Throwable) {
            false
        }
        if (!running) return ShizukuState.NOT_RUNNING
        return try {
            val granted = Shizuku.isPreV11() ||
                Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED
            if (granted) ShizukuState.READY else ShizukuState.PERMISSION_NEEDED
        } catch (error: Throwable) {
            ShizukuState.PERMISSION_NEEDED
        }
    }

    fun isInstalled(context: Context): Boolean = try {
        context.packageManager.getPackageInfo(PACKAGE, 0)
        true
    } catch (error: PackageManager.NameNotFoundException) {
        false
    }

    fun requestPermission(): Boolean = try {
        Shizuku.requestPermission(0)
        true
    } catch (error: Throwable) {
        false
    }

    fun openInstallPage(context: Context) {
        openUrl(context, RELEASES_URL)
    }

    fun openUrl(context: Context, url: String) {
        val intent = Intent(Intent.ACTION_VIEW, Uri.parse(url))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        runCatching { context.startActivity(intent) }
    }

    /*
     * Shizuku 13.x keeps newProcess() private in its client API, so the shell
     * bridge is resolved once through reflection. Without Shizuku (or when the
     * method is missing) every call fails cleanly and callers fall back to SAF.
     */
    private val newProcess: java.lang.reflect.Method? by lazy {
        runCatching {
            Shizuku::class.java
                .getDeclaredMethod(
                    "newProcess",
                    Array<String>::class.java,
                    Array<String>::class.java,
                    String::class.java,
                )
                .apply { isAccessible = true }
        }.getOrNull()
    }

    /** Runs a shell command through Shizuku; returns the exit code or -1. */
    fun runShell(vararg command: String): Int {
        val method = newProcess ?: return -1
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

    private var shellReadyCache: Boolean? = null

    /**
     * True when the shell bridge really answers. Shizuku can report READY while
     * the client API exposes no process method; callers must not promise a
     * Shizuku write before this returns true.
     */
    fun shellReady(): Boolean {
        if (shellReadyCache == true) return true
        val ok = runShell("true") == 0
        if (ok) shellReadyCache = true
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
