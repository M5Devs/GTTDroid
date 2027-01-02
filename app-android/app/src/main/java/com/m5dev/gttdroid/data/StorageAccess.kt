/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.Settings
import android.system.ErrnoException
import android.system.Os
import android.system.OsConstants
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import java.io.File

/** How a station archive reaches `Android/data/<game>/files/audio/STREAMS`. */
enum class StorageMode { DIRECT, SHIZUKU, SAF }

/** What the "Grant storage access" button must launch on this device. */
enum class AccessAction {
    RUNTIME_PERMISSION,
    APP_SETTINGS,
    SHIZUKU_INSTALL,
    SHIZUKU_START,
    SHIZUKU_PERMISSION,
    SAF_TREE,
    NONE,
}

/** Result of `mkdirs()` plus a one-byte probe file in the target directory. */
data class WriteProbe(val mkdirs: String, val probe: String, val ok: Boolean) {
    fun describe(): String = "mkdirs=$mkdirs, probe=$probe"
}

/**
 * Everything that decides whether a write into `Android/data` can work:
 *
 * - Android 10 and below need the runtime `WRITE_EXTERNAL_STORAGE` grant and
 *   `isExternalStorageLegacy()`; `requestLegacyExternalStorage="true"` in the
 *   manifest is what makes that flag stay true with `targetSdk = 35`.
 * - Android 11+ hides `Android/data` from apps, and some OEM ROMs (ColorOS on
 *   the Oppo A15 among them) refuse it even on API 29. Then the archive can
 *   only be placed by Shizuku (shell) or through a user-granted SAF tree.
 */
/**
 * What the Storage Access card should say, derived once so the card cannot
 * disagree with the action button: on Android 11+ a direct `File` write is
 * always false, and "blocked" was wrong copy when Shizuku had already been
 * granted and its shell answered.
 */
enum class AccessHeadline {
    READY_DIRECT,
    READY_SHIZUKU,
    NEED_PERMISSION,
    BLOCKED,
    ;

    val ready: Boolean get() = this == READY_DIRECT || this == READY_SHIZUKU
}

data class StorageReport(
    val sdkInt: Int,
    val legacy: Boolean,
    val readGranted: Boolean,
    val writeGranted: Boolean,
    val permissionDeclared: Boolean,
    val permanentlyDenied: Boolean,
    val targetDir: String,
    val targetExists: Boolean,
    val write: WriteProbe,
    val shizuku: ShizukuState,
    val shizukuShell: Boolean,
    val safTree: Boolean,
    val shizukuProbe: ShizukuProbe = ShizukuProbe(),
) {
    /** API <= 29 with the permission declared but not granted yet. */
    val needsRuntimePermission: Boolean
        get() = sdkInt <= 29 && permissionDeclared && !writeGranted

    /** Best way to write right now, or null when nothing is available yet. */
    val preferred: StorageMode?
        get() = when {
            write.ok -> StorageMode.DIRECT
            shizuku == ShizukuState.READY && shizukuShell -> StorageMode.SHIZUKU
            safTree -> StorageMode.SAF
            else -> null
        }

    val blocked: Boolean get() = preferred == null

    /** Shizuku is granted *and* its shell answers: writes will work through it. */
    val viaShizuku: Boolean get() = preferred == StorageMode.SHIZUKU

    val headline: AccessHeadline
        get() = when {
            write.ok -> AccessHeadline.READY_DIRECT
            viaShizuku -> AccessHeadline.READY_SHIZUKU
            needsRuntimePermission -> AccessHeadline.NEED_PERMISSION
            else -> AccessHeadline.BLOCKED
        }

    fun action(): AccessAction = StorageAccess.actionFor(this)

    /** Copyable details for the expandable error section. */
    fun details(): String = buildString {
        appendLine("target=$targetDir")
        appendLine("exists=$targetExists")
        appendLine("sdk=$sdkInt legacy=$legacy")
        appendLine(
            "read=$readGranted write=$writeGranted declared=$permissionDeclared " +
                "permanentlyDenied=$permanentlyDenied",
        )
        appendLine("${write.describe()}")
        appendLine("shizuku=$shizuku ${shizukuProbe.describe()}")
        appendLine("safTree=$safTree preferred=${preferred ?: "none"}")
    }.trimEnd()
}

object StorageAccess {
    /* Stable Linux errno values; ABI-independent on Android. */
    const val EPERM = 1
    const val EIO = 5
    const val EACCES = 13
    const val ENOTDIR = 20
    const val EMFILE = 24
    const val ENOSPC = 28
    const val EROFS = 30
    const val EDQUOT = 122

    const val WRITE = Manifest.permission.WRITE_EXTERNAL_STORAGE
    const val READ = Manifest.permission.READ_EXTERNAL_STORAGE

    /** The folder GTA: SA reads station archives from. */
    fun streamsDir(): File = File(
        "/storage/emulated/0/Android/data/${GamePaths.PACKAGE}/files/audio/STREAMS",
    )

    /** `files/` above STREAMS, the folder the SAF picker should hand over. */
    fun gameFilesDir(): String =
        "/storage/emulated/0/Android/data/${GamePaths.PACKAGE}/files"

    fun hasPermission(context: Context, permission: String): Boolean =
        ContextCompat.checkSelfPermission(context, permission) == PackageManager.PERMISSION_GRANTED

    /** WRITE_EXTERNAL_STORAGE is declared with maxSdkVersion=29 in the manifest. */
    fun declaresWrite(sdkInt: Int): Boolean = sdkInt <= 29

    /** READ_EXTERNAL_STORAGE is declared with maxSdkVersion=32 in the manifest. */
    fun declaresRead(sdkInt: Int): Boolean = sdkInt <= 32

    /**
     * Legacy storage is what allows plain paths into `Android/data` on API 29.
     * `Environment.isExternalStorageLegacy()` exists from API 29; below that
     * every app is legacy by definition.
     */
    fun isLegacyStorage(): Boolean = if (Build.VERSION.SDK_INT < 29) {
        true
    } else {
        try {
            Environment.isExternalStorageLegacy()
        } catch (error: Throwable) {
            false
        }
    }

    /** Human-readable errno; this is what ends up in the error details. */
    fun describeErrno(errno: Int): String = when (errno) {
        EACCES -> "EACCES (permission denied)"
        EPERM -> "EPERM (operation not permitted)"
        EROFS -> "EROFS (read-only file system)"
        ENOSPC -> "ENOSPC (no space left on device)"
        EDQUOT -> "EDQUOT (disk quota exceeded)"
        ENOTDIR -> "ENOTDIR (not a directory)"
        EMFILE -> "EMFILE (too many open files)"
        EIO -> "EIO (input/output error)"
        else -> "errno $errno"
    }

    /** Which action the "Grant storage access" button should run. */
    fun actionFor(report: StorageReport): AccessAction = when {
        report.needsRuntimePermission ->
            if (report.permanentlyDenied) AccessAction.APP_SETTINGS else AccessAction.RUNTIME_PERMISSION
        /* Direct, Shizuku or SAF already usable: nothing to grant. */
        report.preferred != null -> AccessAction.NONE
        report.shizuku == ShizukuState.NOT_INSTALLED -> AccessAction.SHIZUKU_INSTALL
        report.shizuku == ShizukuState.NOT_RUNNING -> AccessAction.SHIZUKU_START
        report.shizuku == ShizukuState.PERMISSION_NEEDED -> AccessAction.SHIZUKU_PERMISSION
        else -> AccessAction.SAF_TREE
    }

    /**
     * Creates the target directory (parents included) and writes one byte into
     * it. The byte is deleted immediately; the return value records exactly
     * what happened, including the errno, so a blocked ROM is diagnosable
     * instead of a bare "write failed".
     */
    fun probe(dir: File, probeName: String): WriteProbe {
        val mkdirs = when {
            dir.isDirectory -> "exists"
            dir.mkdirs() && dir.isDirectory -> "created"
            else -> "failed"
        }
        if (!dir.isDirectory) {
            return WriteProbe(mkdirs, "skipped (no directory)", false)
        }
        val probe = File(dir, probeName)
        probe.delete()
        return try {
            val fd = Os.open(
                probe.absolutePath,
                OsConstants.O_WRONLY or OsConstants.O_CREAT or OsConstants.O_EXCL,
                0x180, /* 0600 */
            )
            try {
                Os.write(fd, byteArrayOf(0x47), 0, 1)
            } finally {
                Os.close(fd)
            }
            val size = probe.length()
            probe.delete()
            if (size == 1L) {
                WriteProbe(mkdirs, "ok", true)
            } else {
                WriteProbe(mkdirs, "short write ($size bytes)", false)
            }
        } catch (error: ErrnoException) {
            probe.delete()
            WriteProbe(mkdirs, describeErrno(error.errno), false)
        } catch (error: Throwable) {
            probe.delete()
            WriteProbe(mkdirs, "${error.javaClass.simpleName}: ${error.message ?: ""}", false)
        }
    }

    /**
     * Full picture for the UI and for error details. [askedBefore] comes from
     * prefs so "permanently denied" can be told apart from "not asked yet".
     */
    fun report(
        context: Context,
        treeUri: Uri?,
        askedBefore: Boolean,
        activity: Activity? = null,
        probeName: String = "gttdroid",
    ): StorageReport {
        val sdk = Build.VERSION.SDK_INT
        val target = streamsDir()
        val writeGranted = hasPermission(context, WRITE)
        val readGranted = hasPermission(context, READ)
        val declared = declaresWrite(sdk)
        val shizukuProbe = ShizukuSupport.probe(context)
        val rationale = if (activity != null && sdk >= 23) {
            try {
                ActivityCompat.shouldShowRequestPermissionRationale(activity, WRITE)
            } catch (error: Throwable) {
                false
            }
        } else {
            false
        }
        val report = StorageReport(
            sdkInt = sdk,
            legacy = isLegacyStorage(),
            readGranted = readGranted,
            writeGranted = writeGranted,
            permissionDeclared = declared,
            permanentlyDenied = sdk <= 29 && declared && !writeGranted && askedBefore && !rationale,
            targetDir = target.absolutePath,
            targetExists = target.isDirectory,
            write = probe(target, "$probeName.probe"),
            /* One probe, three answers: state, shell and the field-by-field
             * detail diagnostics print (ping vs permission vs shell). */
            shizuku = ShizukuSupport.stateOf(shizukuProbe, sdk),
            shizukuShell = shizukuProbe.shell,
            safTree = treeUri != null,
            shizukuProbe = shizukuProbe,
        )
        return report
    }

    /** Opens this app's settings page, where a denied permission can be reset. */
    fun openAppSettings(context: Context): Boolean = try {
        val intent = Intent(
            Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
            Uri.fromParts("package", context.packageName, null),
        ).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        context.startActivity(intent)
        true
    } catch (error: Throwable) {
        false
    }
}
