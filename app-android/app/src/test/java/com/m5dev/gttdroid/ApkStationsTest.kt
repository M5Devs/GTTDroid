/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.data.GameArchive
import com.m5dev.gttdroid.data.GameInstall
import com.m5dev.gttdroid.data.GamePaths
import com.m5dev.gttdroid.data.GameStatus
import com.m5dev.gttdroid.domain.ApkAttempt
import com.m5dev.gttdroid.domain.ApkPlan
import com.m5dev.gttdroid.domain.ApkStations
import com.m5dev.gttdroid.domain.ObbStationHit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The Oppo A73 runs GTA: SA 2.11.277 "AIO": 2.46 GB, no `main.*.obb`, the
 * station archives inside `base.apk`. These are the pure decisions behind that
 * install — which archive is asked, and what is said when the entry cannot be
 * streamed — so they run without a device.
 */
class ApkStationsTest {
    private val gb = 1024L * 1024L * 1024L

    private fun base(bytes: Long) = GameArchive("/data/app/base.apk", bytes)

    private fun split(name: String, bytes: Long) =
        GameArchive("/data/app/split_$name.apk", bytes)

    private fun hit(
        name: String? = "assets/audio/streams/CH.osw",
        method: Int = ApkStations.METHOD_STORE,
        found: Boolean = true,
        entries: Int = 4200,
        samples: List<String> = emptyList(),
    ) = ObbStationHit(
        found = found,
        name = name,
        offset = 1234L,
        size = 1_048_576L,
        entries = entries,
        samples = samples,
        method = method,
        code = "CH.osw",
    )

    @Test
    fun aBigApkWithoutAnObbIsAnAioInstall() {
        val install = GameInstall(listOf(base(2_460_000_000L)))
        assertTrue(install.aio)
        assertEquals(2_460_000_000L, install.totalBytes)
        assertEquals("base.apk", install.label)

        val status = GameStatus(
            dataDir = "/storage/emulated/0/Android/data/${GamePaths.PACKAGE}",
            obbDir = null,
            modsDir = null,
            pluginInstalled = false,
            obbFiles = emptyList(),
            accessible = true,
            apk = install,
        )
        assertTrue(status.aio)
    }

    @Test
    fun anObbInstallIsNotAioEvenWhenTheApkIsLarge() {
        val install = GameInstall(listOf(base(2_460_000_000L)))
        val withObb = GameStatus(
            dataDir = null,
            obbDir = "/storage/emulated/0/Android/obb/x",
            modsDir = null,
            pluginInstalled = false,
            obbFiles = listOf("/storage/emulated/0/Android/obb/x/main.9.com.x.obb"),
            accessible = false,
            apk = install,
        )
        assertFalse(withObb.aio)

        val shell = GameInstall(listOf(base(90L * 1024L * 1024L)))
        assertFalse(shell.aio)
        assertFalse(
            GameStatus(null, null, null, false, emptyList(), false, shell).aio,
        )
    }

    @Test
    fun baseApkIsAskedBeforeTheSplits() {
        val install = GameInstall(listOf(base(2 * gb), split("config.arm64", 4L * 1024L)))
        assertEquals(
            listOf("/data/app/base.apk", "/data/app/split_config.arm64.apk"),
            install.archives.map { it.path },
        )
    }

    @Test
    fun theStationIsFoundInTheArchiveThatHasIt() {
        val base = base(2 * gb)
        val split = split("assets", 40L * 1024L)
        val choice = ApkStations.choose(
            listOf(
                ApkAttempt(base, hit(found = false, samples = listOf("assets/audio/streams/CH.osw"))),
                ApkAttempt(split, hit(name = "assets/audio/streams/CH.osw")),
            ),
        )
        assertTrue(choice.found)
        assertEquals(split, choice.archive)
        assertEquals("assets/audio/streams/CH.osw", choice.entry)
        assertTrue(choice.notes.first(), choice.notes.first().contains("base.apk"))
    }

    @Test
    fun aStoreHitInTheBaseApkWinsImmediately() {
        val base = base(2 * gb)
        val choice = ApkStations.choose(
            listOf(
                ApkAttempt(base, hit()),
                ApkAttempt(split("assets", 1024L), hit(name = "assets/audio/streams/CH.osw")),
            ),
        )
        assertTrue(choice.found)
        assertEquals(base, choice.archive)
        assertEquals(1, choice.notes.size)
    }

    @Test
    fun aStoreHitIsStreamedWithoutWritingAnything() {
        val choice = ApkStations.choose(listOf(ApkAttempt(base(2 * gb), hit())))
        assertTrue(choice.found)
        assertEquals(ApkPlan.STREAM, choice.plan)
        assertTrue(choice.notes.single(), choice.notes.single().contains("STORE"))
    }

    @Test
    fun aDeflatedAssetIsInflatedInsteadOfReportedMissing() {
        /* aapt2 deflates ".osw" by default, so an AIO built without a
         * no-compress rule has its station at method 8: usable, not missing. */
        val choice = ApkStations.choose(
            listOf(ApkAttempt(base(2 * gb), hit(method = ApkStations.METHOD_DEFLATE))),
        )
        assertTrue(choice.found)
        assertEquals(ApkPlan.INFLATE, choice.plan)
        assertEquals("assets/audio/streams/CH.osw", choice.entry)
        val note = choice.notes.single()
        assertTrue(note, note.contains("DEFLATE"))
        assertTrue(note, note.contains("inflated to cache"))
    }

    @Test
    fun aDeflatedBaseStillLetsASplitServeFirst() {
        /* The base is asked first, so a DEFLATE base is taken there: the
         * inflater costs 28 MB of cache but keeps the user's station. */
        val choice = ApkStations.choose(
            listOf(
                ApkAttempt(base(2 * gb), hit(method = ApkStations.METHOD_DEFLATE)),
                ApkAttempt(split("assets", 1024L), hit(name = "streams/CH.osw")),
            ),
        )
        assertEquals(base(2 * gb), choice.archive)
        assertEquals(ApkPlan.INFLATE, choice.plan)
    }

    @Test
    fun anUnknownMethodIsNotUsable() {
        val choice = ApkStations.choose(
            listOf(ApkAttempt(base(2 * gb), hit(method = 99))),
        )
        assertFalse(choice.found)
        assertNull(choice.plan)
        assertTrue(choice.notes.single(), choice.notes.single().contains("method=99"))
    }

    @Test
    fun aMissListsWhatEachArchiveHolds() {
        val choice = ApkStations.choose(
            listOf(
                ApkAttempt(
                    base(2 * gb),
                    hit(
                        found = false,
                        entries = 3,
                        samples = listOf("assets/audio/streams/CO.osw", "assets/x.txt"),
                    ),
                ),
                ApkAttempt(split("config", 9L), null),
            ),
        )
        assertFalse(choice.found)
        assertEquals(2, choice.notes.size)
        assertTrue(choice.notes[0], choice.notes[0].contains("assets/audio/streams/CO.osw"))
        assertTrue(choice.notes[0], choice.notes[0].contains("3 entries"))
        assertTrue(choice.notes[1], choice.notes[1].contains("unreadable"))
    }

    @Test
    fun methodNamesCoverTheZipMethodsGttCoreReports() {
        assertEquals("STORE", ApkStations.methodName(0))
        assertEquals("DEFLATE", ApkStations.methodName(8))
        assertEquals("method=99", ApkStations.methodName(99))
    }
}
