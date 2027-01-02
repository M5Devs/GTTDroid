/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.ShizukuShell
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Shizuku runs `sh` as uid 2000, so every path in these commands crosses a
 * shell that treats `'`, spaces, `$` and `;` specially. A quote bug here is a
 * broken install on a user's phone, not a compile error.
 */
class ShizukuShellTest {
    @Test
    fun plainPathsAreQuoted() {
        assertEquals("'/sdcard/a b/c.osw'", ShizukuShell.quote("/sdcard/a b/c.osw"))
    }

    @Test
    fun singleQuoteClosesReopensAndEscapes() {
        assertEquals("'it'\\''s'", ShizukuShell.quote("it's"))
    }

    @Test
    fun shellMetacharactersStayLiteral() {
        val hostile = "/tmp/\$(reboot); rm -rf /.osw"
        val quoted = ShizukuShell.quote(hostile)
        assertTrue(quoted, quoted.startsWith("'") && quoted.endsWith("'"))
        assertEquals("/tmp/\$(reboot); rm -rf /.osw", quoted.trim('\''))
    }

    @Test
    fun sinkWritesTempThenRenames() {
        val command = ShizukuShell.sink("/storage/emulated/0/Android/data/g/files/audio/STREAMS/MH.osw")
        assertEquals(
            "mkdir -p '/storage/emulated/0/Android/data/g/files/audio/STREAMS' && " +
                "cat > '/storage/emulated/0/Android/data/g/files/audio/STREAMS/MH.osw.tmp' && " +
                "mv -f '/storage/emulated/0/Android/data/g/files/audio/STREAMS/MH.osw.tmp' " +
                "'/storage/emulated/0/Android/data/g/files/audio/STREAMS/MH.osw'",
            command,
        )
    }

    @Test
    fun sinkNeverNamesANonExistentFolder() {
        assertTrue(ShizukuShell.sink("/a/b/c").startsWith("mkdir -p '/a/b' "))
        assertTrue(ShizukuShell.sink("bare.osw").startsWith("mkdir -p '.' "))
        assertTrue(ShizukuShell.sink("/root.osw").startsWith("mkdir -p '/' "))
    }

    @Test
    fun sourceAndSizeReadTheGameSideFile() {
        assertEquals("cat '/x/MH.osw'", ShizukuShell.source("/x/MH.osw"))
        /* The redirect keeps `wc` from appending the file name. */
        assertEquals("wc -c < '/x/MH.osw'", ShizukuShell.size("/x/MH.osw"))
    }

    @Test
    fun probesAndCleanupUseTheSameQuoting() {
        assertEquals("test -f '/x/MH.osw'", ShizukuShell.isFile("/x/MH.osw"))
        assertEquals("test -d '/x/streams'", ShizukuShell.isDir("/x/streams"))
        assertEquals("rm -f '/x/MH.osw.tmp'", ShizukuShell.dropTemp("/x/MH.osw"))
        assertEquals("rm -f '/x/MH.osw'", ShizukuShell.removeFile("/x/MH.osw"))
    }

    @Test
    fun wcOutputParsesToAByteCount() {
        assertEquals(28_000_000L, ShizukuShell.parseSize("28000000\n"))
        assertEquals(0L, ShizukuShell.parseSize(" 0 "))
        assertNull(ShizukuShell.parseSize(""))
        assertNull(ShizukuShell.parseSize("wc: '/x' No such file or directory"))
    }

    @Test
    fun theExistingFolderWinsSoTheGameFindsTheStation() {
        val canonical = "/storage/emulated/0/Android/data/g/files/audio/STREAMS"
        assertEquals(canonical, ShizukuShell.stationDir(canonical, lowerCaseExists = false))
        assertEquals(
            "/storage/emulated/0/Android/data/g/files/audio/streams",
            ShizukuShell.stationDir(canonical, lowerCaseExists = true),
        )
    }

    @Test
    fun parentOfHandlesRootAndBareNames() {
        assertEquals("/a/b", ShizukuShell.parentOf("/a/b/c.osw"))
        assertEquals("/", ShizukuShell.parentOf("/c.osw"))
        assertEquals(".", ShizukuShell.parentOf("c.osw"))
    }
}
