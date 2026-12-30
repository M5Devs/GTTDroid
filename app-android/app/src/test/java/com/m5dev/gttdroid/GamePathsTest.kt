/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.data.GamePaths
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GamePathsTest {
    @Test
    fun pluginLibraryNames() {
        assertTrue(GamePaths.isPluginLibrary("libgttradio.so"))
        assertTrue(GamePaths.isPluginLibrary("libgttradio64.so"))
        assertFalse(GamePaths.isPluginLibrary("libgttradio.so.bak"))
        assertFalse(GamePaths.isPluginLibrary("libother.so"))
        assertFalse(GamePaths.isPluginLibrary("gttradio.so"))
    }

    @Test
    fun candidatesPointAtTheGame() {
        assertTrue(GamePaths.dataDirCandidates().all { it.contains(GamePaths.PACKAGE) })
        assertTrue(GamePaths.modsDirCandidates().any { it.endsWith("/mods") })
        assertTrue(GamePaths.modsDirCandidates().any { it.contains("AMLMods") })
    }
}
