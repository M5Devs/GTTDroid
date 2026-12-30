/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.data.PathCheck
import java.io.File
import java.nio.file.Files
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PathCheckTest {
    @Test
    fun emptyPathIsRejected() {
        val report = PathCheck.inspect("   ")
        assertFalse(report.exists)
        assertEquals("empty path", report.message)
    }

    @Test
    fun missingPathIsReported() {
        val report = PathCheck.inspect("/storage/emulated/0/no-such-folder-gtt")
        assertFalse(report.exists)
        assertEquals("path not found", report.message)
        assertEquals(0, report.audioFiles)
    }

    @Test
    fun fileInsteadOfFolderIsReported() {
        val file = Files.createTempFile("gtt-path", ".mp3").toFile()
        val report = PathCheck.inspect(file.absolutePath)
        assertTrue(report.exists)
        assertFalse(report.isDirectory)
        assertEquals("not a folder", report.message)
        file.delete()
    }

    @Test
    fun countsAudioFilesRecursively() {
        val root = Files.createTempDirectory("gtt-path").toFile()
        File(root, "a.mp3").writeText("x")
        File(root, "b.WAV").writeText("x")
        File(root, "notes.txt").writeText("x")
        val sub = File(root, "sub").apply { mkdirs() }
        File(sub, "c.ogg").writeText("x")

        val report = PathCheck.inspect(root.absolutePath)
        assertTrue(report.exists)
        assertTrue(report.isDirectory)
        assertTrue(report.readable)
        assertEquals(3, report.audioFiles)
        assertEquals("3 audio files", report.message)
        root.deleteRecursively()
    }

    @Test
    fun nonRecursiveSkipsSubfolders() {
        val root = Files.createTempDirectory("gtt-path").toFile()
        File(root, "a.mp3").writeText("x")
        val sub = File(root, "sub").apply { mkdirs() }
        File(sub, "c.ogg").writeText("x")

        assertEquals(1, PathCheck.inspect(root.absolutePath, recursive = false).audioFiles)
        assertEquals(2, PathCheck.inspect(root.absolutePath, recursive = true).audioFiles)
        root.deleteRecursively()
    }

    @Test
    fun audioExtensionsAreCaseInsensitive() {
        assertTrue(PathCheck.isAudio("TRACK.MP3"))
        assertTrue(PathCheck.isAudio("track.wav"))
        assertTrue(PathCheck.isAudio("track.ogg"))
        assertFalse(PathCheck.isAudio("cover.jpg"))
        assertFalse(PathCheck.isAudio("noextension"))
    }

    @Test
    fun quickPicksAreAbsolutePaths() {
        val picks = PathCheck.quickPicks()
        assertTrue(picks.isNotEmpty())
        assertTrue(picks.all { it.startsWith("/") })
    }
}
