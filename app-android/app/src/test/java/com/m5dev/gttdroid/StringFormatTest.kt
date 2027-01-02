/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Guards the class of bug that shipped `أندرويد d$1%` on the Storage Access
 * card: a string with a `%1$d` placeholder rendered through a call that passed
 * no argument, so the raw specifier reached the screen (and read right-to-left
 * as `d$1%`).
 *
 * The check is static: every `R.string.X` used inside `stringResource(...)` or
 * `getString(...)` without a second argument must have no placeholder, and any
 * catalog string that does have one must be reachable only from a formatted
 * call. Strings passed around as ids (e.g. `labelRes = R.string.x`) are not
 * verifiable this way and are skipped.
 */
class StringFormatTest {
    private val catalogs = listOf(
        File("src/main/res/values/strings.xml"),
        File("src/main/res/values-ar/strings.xml"),
    )
    private val sources = File("src/main/java")

    private val callOpeners = listOf(
        "stringResource(",
        "pluralStringResource(",
        "getString(",
        "getQuantityString(",
    )

    private fun strings(file: File): Map<String, String> {
        assertTrue("missing ${file.path}", file.isFile)
        val pattern = Regex("<string name=\"([^\"]+)\">(.*?)</string>", RegexOption.DOT_MATCHES_ALL)
        return pattern.findAll(file.readText()).associate { it.groupValues[1] to it.groupValues[2] }
    }

    /** `%1$d`, `%2$s`, `%d`, `%s` - `%%` is a literal percent, not a specifier. */
    private fun placeholders(value: String): List<String> =
        Regex("%(?:\\d+\\$)?[sd]").findAll(value.replace("%%", "")).map { it.value }.toList()

    private fun ktFiles(): List<File> =
        sources.walkTopDown().filter { it.isFile && it.extension == "kt" }.toList()

    /**
     * True when the `R.string.` at [idStart] sits inside one of [callOpeners]
     * and that call has an argument after the id (a depth-1 comma past it).
     */
    private fun hasArguments(text: String, idStart: Int): Boolean? {
        val opener = callOpeners
            .mapNotNull { token ->
                val at = text.lastIndexOf(token, idStart)
                if (at < 0) null else at to at + token.length
            }
            .maxByOrNull { it.first }
            ?: return null
        val openParen = opener.second - 1
        var depth = 0
        var index = openParen
        while (index < text.length) {
            when (text[index]) {
                '(' -> depth++
                ')' -> {
                    depth--
                    if (depth == 0) return false
                }
                ',' -> if (depth == 1 && index > idStart) return true
            }
            index++
        }
        return false
    }

    @Test
    fun noStringWithPlaceholdersIsRenderedWithoutArguments() {
        val formatted = catalogs
            .flatMap { strings(it).entries }
            .filter { placeholders(it.value).isNotEmpty() }
            .map { it.key }
            .toSet()
        assertTrue("no placeholders found at all - the parser is broken", formatted.isNotEmpty())

        val offences = mutableListOf<String>()
        for (file in ktFiles()) {
            val text = file.readText()
            for (match in Regex("R\\.string\\.(\\w+)").findAll(text)) {
                val name = match.groupValues[1]
                if (name !in formatted) continue
                if (hasArguments(text, match.range.first) == false) {
                    val line = text.take(match.range.first).count { it == '\n' } + 1
                    offences += "${file.name}:$line $name"
                }
            }
        }
        assertEquals(
            "these render a %1\$s-style placeholder without passing a value",
            emptyList<String>(),
            offences,
        )
    }

    @Test
    fun storageAccessOsRowDoesNotCarryAPlaceholder() {
        /* The label row: `KeyValueRow(stringResource(R.string.access_os), ...)`.
         * The version number belongs to the value line below it. */
        for (file in catalogs) {
            val os = strings(file).getValue("access_os")
            assertFalse("${file.name}: access_os = $os", os.contains("%"))
            assertTrue("${file.name}: access_os = $os", os.isNotBlank())
        }
        val scoped = strings(catalogs.first()).getValue("access_os_scoped")
        assertEquals(listOf("%1\$d"), placeholders(scoped))
    }

    @Test
    fun placeholdersAreNumberedFromOne() {
        for (file in catalogs) {
            for ((key, value) in strings(file)) {
                val numbered = placeholders(value)
                    .filter { it.contains('$') }
                    .map { it.substringAfter('%').substringBefore('$').toInt() }
                    .distinct()
                    .sorted()
                if (numbered.isEmpty()) continue
                assertEquals("${file.name}: $key places $numbered", (1..numbered.size).toList(), numbered)
            }
        }
    }
}
