/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import com.m5dev.gttdroid.domain.ShellStream
import com.m5dev.gttdroid.domain.ShizukuShell
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.OutputStream
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.File
import java.util.concurrent.TimeUnit

/**
 * A 28 MB station is pumped through this object into a Shizuku process; a
 * short write or a full-heap buffer here is a corrupt archive on the phone.
 */
class ShellStreamTest {
    /** Records the largest single write and the total, and keeps the bytes. */
    private class Recorder : OutputStream() {
        val bytes = ByteArrayOutputStream()
        var largest = 0
        var flushCount = 0

        override fun write(b: Int) {
            bytes.write(b)
            largest = maxOf(largest, 1)
        }

        override fun write(b: ByteArray, off: Int, len: Int) {
            bytes.write(b, off, len)
            largest = maxOf(largest, len)
        }

        override fun flush() {
            flushCount++
        }
    }

    @Test
    fun everyByteArrivesInFixedWindows() {
        val payload = ByteArray(3 * ShizukuShell.CHUNK_BYTES + 777) { (it % 251).toByte() }
        val sink = Recorder()
        val written = ShellStream.pump(ByteArrayInputStream(payload), sink)

        assertEquals(payload.size.toLong(), written)
        assertArrayEquals(payload, sink.bytes.toByteArray())
        assertTrue("largest write ${sink.largest}", sink.largest <= ShizukuShell.CHUNK_BYTES)
        assertEquals("flush once, after the last window", 1, sink.flushCount)
    }

    @Test
    fun anEmptySourceWritesNothingAndStillFlushes() {
        val sink = Recorder()
        assertEquals(0L, ShellStream.pump(ByteArrayInputStream(ByteArray(0)), sink))
        assertEquals(0, sink.largest)
        assertEquals(1, sink.flushCount)
    }

    @Test
    fun theRunningTotalReachesTheLastByte() {
        val totals = mutableListOf<Long>()
        val size = 5 * ShizukuShell.CHUNK_BYTES
        ShellStream.pump(
            ByteArrayInputStream(ByteArray(size)),
            Recorder(),
            onBytes = { totals += it },
        )
        assertEquals(listOf(65_536L, 131_072L, 196_608L, 262_144L, 327_680L), totals)
    }

    @Test
    fun aSmallerChunkIsHonoured() {
        val sink = Recorder()
        val written = ShellStream.pump(ByteArrayInputStream(ByteArray(10)), sink, chunk = 4)
        assertEquals(10L, written)
        assertEquals(4, sink.largest)
    }

    @Test
    fun aBrokenSinkSaysHowFarItGot() {
        val failing = object : OutputStream() {
            private var written = 0
            override fun write(b: Int) = throw IOException("EPIPE")
            override fun write(b: ByteArray, off: Int, len: Int) {
                written += len
                if (written > 8) throw IOException("EPIPE")
            }
        }
        try {
            ShellStream.pump(ByteArrayInputStream(ByteArray(20)), failing, chunk = 8)
            fail("the IOException should have reached the caller")
        } catch (error: IOException) {
            assertTrue(error.message ?: "", (error.message ?: "").contains("bytes"))
            assertEquals("EPIPE", error.cause?.message)
        }
    }

    /**
     * The command text is checked against a real `sh`, not against itself: the
     * apostrophe, the space, the `mkdir -p`, the stdin redirect and the rename
     * all have to survive one shell parse.
     */
    @Test
    fun aRealShellAcceptsTheSinkCommand() {
        assumeTrue(File("/bin/sh").canExecute())
        val folder = File(System.getProperty("java.io.tmpdir"), "gtt-sink-${System.nanoTime()}")
        assertTrue(folder.mkdirs())
        val destination = File(folder, "it's a station.osw").path
        val payload = ByteArray(2 * ShizukuShell.CHUNK_BYTES + 3) { (it % 97).toByte() }
        try {
            val process = ProcessBuilder("/bin/sh", "-c", ShizukuShell.sink(destination)).start()
            assertEquals(payload.size.toLong(), ShellStream.pump(ByteArrayInputStream(payload), process.outputStream))
            process.outputStream.close()
            assertTrue(process.waitFor(30, TimeUnit.SECONDS))
            assertEquals(0, process.exitValue())
            assertArrayEquals(payload, File(destination).readBytes())
            assertFalse("the temp file was renamed away", File(destination + ".tmp").exists())

            val size = ProcessBuilder("/bin/sh", "-c", ShizukuShell.size(destination)).start()
            val reported = size.inputStream.bufferedReader().readText()
            assertTrue(size.waitFor(30, TimeUnit.SECONDS))
            assertEquals(payload.size.toLong(), ShizukuShell.parseSize(reported))
        } finally {
            folder.deleteRecursively()
        }
    }

    @Test
    fun aZeroChunkIsRejected() {
        try {
            ShellStream.pump(ByteArrayInputStream(ByteArray(1)), Recorder(), chunk = 0)
            fail("chunk must be positive")
        } catch (expected: IllegalArgumentException) {
            assertTrue(expected.message ?: "", (expected.message ?: "").contains("positive"))
        }
    }
}
