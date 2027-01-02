/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Package visibility, the bug that cost a device round trip: since Android 11
 * `getApplicationInfo()` throws [android.content.pm.PackageManager.NameNotFoundException]
 * for an installed app the manifest does not name in `<queries>`. GTA: SA
 * 2.11.277 was installed on an Oppo A73 and GTTDroid reported "not installed".
 *
 * The check reads the same constant the app queries, so a rename on one side
 * cannot silently pass.
 */
class ManifestQueriesTest {
    private val module: File = File(".")
    private val manifest = File(module, "src/main/AndroidManifest.xml")

    /** `src/main/java/<this test's package>/data/...`, never a retyped id. */
    private fun mainSource(name: String): File {
        val dir = javaClass.packageName!!.replace('.', '/')
        return File(module, "src/main/java/$dir/data/$name")
    }

    private fun queries(): String {
        val text = manifest.readText()
        val block = Regex("<queries>(.*?)</queries>", RegexOption.DOT_MATCHES_ALL)
            .find(text)?.groupValues?.get(1)
        assertTrue("no <queries> block in ${manifest.path}", block != null)
        return block!!
    }

    private fun declaredPackages(): List<String> =
        Regex("<package\\s+android:name=\"([^\"]+)\"")
            .findAll(queries())
            .map { it.groupValues[1] }
            .toList()

    @Test
    fun theGamePackageTheAppQueriesIsVisible() {
        val gamePaths = mainSource("GamePaths.kt").readText()
        val game = Regex("const val PACKAGE = \"([^\"]+)\"")
            .find(gamePaths)?.groupValues?.get(1)
        assertTrue("no PACKAGE constant in GamePaths.kt", game != null)
        assertEquals(
            "<queries> must name the package GamePaths.PACKAGE queries",
            listOf(game!!),
            declaredPackages().filter { it == game },
        )
    }

    @Test
    fun theShizukuAppStaysVisible() {
        assertTrue(
            "the Shizuku package left <queries>",
            declaredPackages().contains("moe.shizuku.privileged.api"),
        )
    }
}
