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
 * English and Arabic must stay in lockstep: a missing translation is a crash
 * waiting for an Arabic user, and a stray "%1$s" mismatch throws at runtime.
 */
class StringParityTest {
    private val english = File("src/main/res/values/strings.xml")
    private val arabic = File("src/main/res/values-ar/strings.xml")

    private fun keys(file: File, tag: String): Map<String, String> {
        val pattern = Regex("<$tag name=\"([^\"]+)\">(.*?)</$tag>", RegexOption.DOT_MATCHES_ALL)
        return pattern.findAll(file.readText()).associate { it.groupValues[1] to it.groupValues[2] }
    }

    @Test
    fun catalogsHaveTheSameStringsAndPlurals() {
        assertTrue("missing ${arabic.path}", arabic.isFile)
        val en = keys(english, "string")
        val ar = keys(arabic, "string")
        assertEquals(en.keys - ar.keys, emptySet<String>())
        assertEquals(ar.keys - en.keys, emptySet<String>())
        assertEquals(en.size, ar.size)

        val enPlurals = keys(english, "plurals")
        val arPlurals = keys(arabic, "plurals")
        assertEquals(enPlurals.keys, arPlurals.keys)
        assertTrue(enPlurals.containsKey("tracks_count"))
    }

    @Test
    fun placeholdersMatch() {
        fun placeholders(value: String) =
            Regex("%(\\d+)\\$[sd]").findAll(value).map { it.groupValues[1] }.toSortedSet()

        val en = keys(english, "string")
        val ar = keys(arabic, "string")
        for ((key, value) in en) {
            val other = ar[key] ?: continue
            assertEquals("placeholders of $key", placeholders(value), placeholders(other))
        }
    }

    @Test
    fun arabicSubtitleDoesNotDuplicateTheDot() {
        val ar = keys(arabic, "string")
        val subtitle = ar.getValue("studio_subtitle")
        assertTrue("studio_subtitle: $subtitle", subtitle.contains(".osw"))
        assertTrue("studio_subtitle: $subtitle", !subtitle.contains("..osw"))
        assertTrue("studio_subtitle must isolate the file names", subtitle.contains("\u2066"))
    }

    @Test
    fun noHardcodedFileCountPhrasesRemain() {
        val en = keys(english, "string")
        assertTrue(en.containsKey("studio_tagline"))
        assertTrue(en.containsKey("custom_tagline"))
        assertTrue(!en.containsKey("studio_packed_value"))
    }
}
