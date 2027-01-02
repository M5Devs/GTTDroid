/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.data.AccessAction
import com.m5dev.gttdroid.data.ShizukuState
import com.m5dev.gttdroid.data.StorageAccess
import com.m5dev.gttdroid.data.StorageMode
import com.m5dev.gttdroid.data.StorageReport
import com.m5dev.gttdroid.data.WriteProbe
import com.m5dev.gttdroid.ui.components.modeOptions
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The Oppo A15 report (Android 10, WRITE_EXTERNAL_STORAGE denied, ColorOS
 * blocking Android/data) must map to "ask for the permission", not to a dead
 * end, and an Android 11+ device must map to Shizuku or the folder picker.
 * These are pure decisions, so they can be tested without a device.
 */
class StorageAccessTest {
    private fun report(
        sdk: Int = 33,
        legacy: Boolean = false,
        writeGranted: Boolean = false,
        declared: Boolean = true,
        permanentlyDenied: Boolean = false,
        mkdirs: String = "exists",
        probe: String = "EACCES (permission denied)",
        writable: Boolean = false,
        shizuku: ShizukuState = ShizukuState.NOT_NEEDED,
        shell: Boolean = false,
        safTree: Boolean = false,
    ) = StorageReport(
        sdkInt = sdk,
        legacy = legacy,
        readGranted = writeGranted,
        writeGranted = writeGranted,
        permissionDeclared = declared,
        permanentlyDenied = permanentlyDenied,
        targetDir = "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/audio/STREAMS",
        targetExists = true,
        write = WriteProbe(mkdirs, probe, writable),
        shizuku = shizuku,
        shizukuShell = shell,
        safTree = safTree,
    )

    @Test
    fun android10WithoutTheGrantAsksForThePermission() {
        val oppo = report(sdk = 29, legacy = true)
        assertTrue(oppo.needsRuntimePermission)
        assertEquals(AccessAction.RUNTIME_PERMISSION, oppo.action())
        assertEquals(null, oppo.preferred)
        assertTrue(oppo.blocked)
    }

    @Test
    fun android10WithTheGrantAndLegacyStorageWritesDirectly() {
        val ready = report(sdk = 29, legacy = true, writeGranted = true, probe = "ok", writable = true)
        assertFalse(ready.needsRuntimePermission)
        assertEquals(StorageMode.DIRECT, ready.preferred)
        assertEquals(AccessAction.NONE, ready.action())
        assertFalse(ready.blocked)
    }

    @Test
    fun permanentlyDeniedSendsTheUserToAppInfo() {
        val denied = report(sdk = 29, legacy = true, permanentlyDenied = true)
        assertEquals(AccessAction.APP_SETTINGS, denied.action())
    }

    @Test
    fun android10ColorosBlockWithTheGrantFallsBackToTheFolderPicker() {
        /* Write granted, legacy storage, but the ROM still returns EACCES.
         * Shizuku is not offered on API 29 (it is not needed there), so the
         * working fallback is the SAF tree. */
        val oppo = report(sdk = 29, legacy = true, writeGranted = true)
        assertFalse(oppo.needsRuntimePermission)
        assertEquals(null, oppo.preferred)
        assertEquals(ShizukuState.NOT_NEEDED, oppo.shizuku)
        assertEquals(AccessAction.SAF_TREE, oppo.action())
    }

    @Test
    fun android11OffersShizukuThenTheFolderPicker() {
        assertEquals(
            AccessAction.SHIZUKU_INSTALL,
            report(shizuku = ShizukuState.NOT_INSTALLED).action(),
        )
        assertEquals(
            AccessAction.SHIZUKU_START,
            report(shizuku = ShizukuState.NOT_RUNNING).action(),
        )
        assertEquals(
            AccessAction.SHIZUKU_PERMISSION,
            report(shizuku = ShizukuState.PERMISSION_NEEDED).action(),
        )
        assertEquals(AccessAction.SAF_TREE, report().action())
    }

    @Test
    fun aGrantedTreeIsAlreadyEnough() {
        val tree = report(safTree = true)
        assertEquals(StorageMode.SAF, tree.preferred)
        assertEquals(AccessAction.NONE, tree.action())
    }

    @Test
    fun readyShizukuPrefersTheShellOverThePicker() {
        val shizuku = report(
            shizuku = ShizukuState.READY,
            shell = true,
            safTree = true,
        )
        assertEquals(StorageMode.SHIZUKU, shizuku.preferred)
        assertEquals(AccessAction.NONE, shizuku.action())
    }

    @Test
    fun aConnectedShizukuWithoutAShellDoesNotPromiseAWrite() {
        val fake = report(shizuku = ShizukuState.READY, shell = false)
        assertEquals(null, fake.preferred)
        assertEquals(AccessAction.SAF_TREE, fake.action())
    }

    @Test
    fun errnoNamesAreTheOnesUsersSeeInTheDetails() {
        assertEquals("EACCES (permission denied)", StorageAccess.describeErrno(StorageAccess.EACCES))
        assertEquals("EROFS (read-only file system)", StorageAccess.describeErrno(StorageAccess.EROFS))
        assertEquals("ENOSPC (no space left on device)", StorageAccess.describeErrno(StorageAccess.ENOSPC))
        assertEquals("EPERM (operation not permitted)", StorageAccess.describeErrno(StorageAccess.EPERM))
        assertEquals("errno 42", StorageAccess.describeErrno(42))
        /* The constants must match Linux, or the details would mislead. */
        assertEquals(13, StorageAccess.EACCES)
        assertEquals(30, StorageAccess.EROFS)
        assertEquals(28, StorageAccess.ENOSPC)
    }

    @Test
    fun detailsCarryEverythingASupportReportNeeds() {
        val details = report(sdk = 29, legacy = true, mkdirs = "failed").details()
        assertTrue(details, details.contains("target=/storage/emulated/0/Android/data/"))
        assertTrue(details, details.contains("sdk=29 legacy=true"))
        assertTrue(details, details.contains("write=false"))
        assertTrue(details, details.contains("mkdirs=failed"))
        assertTrue(details, details.contains("EACCES"))
        assertTrue(details, details.contains("shizuku=NOT_NEEDED"))
    }

    @Test
    fun manifestDeclarationsMatchTheAndroidVersionRules() {
        assertTrue(StorageAccess.declaresWrite(29))
        assertFalse(StorageAccess.declaresWrite(30))
        assertTrue(StorageAccess.declaresRead(32))
        assertFalse(StorageAccess.declaresRead(33))
    }

    @Test
    fun onlyViablePathsAreOfferedAsModes() {
        assertEquals(emptyList<StorageMode>(), modeOptions(report()))
        assertEquals(
            listOf(StorageMode.DIRECT),
            modeOptions(report(writable = true, probe = "ok")),
        )
        assertEquals(
            listOf(StorageMode.DIRECT, StorageMode.SHIZUKU, StorageMode.SAF),
            modeOptions(
                report(
                    writable = true,
                    probe = "ok",
                    shizuku = ShizukuState.READY,
                    shell = true,
                    safTree = true,
                ),
            ),
        )
    }
}
