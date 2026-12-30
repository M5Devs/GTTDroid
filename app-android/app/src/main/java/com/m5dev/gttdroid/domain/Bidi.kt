/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

/** Unicode LEFT-TO-RIGHT ISOLATE / POP DIRECTIONAL ISOLATE. */
const val LRI = "\u2066"
const val PDI = "\u2069"

/**
 * Wraps technical text (paths, package ids, file names, sizes) in a
 * left-to-right isolate so an Arabic paragraph cannot reorder it or move a
 * leading slash to the end of the line.
 */
fun ltr(text: String): String = LRI + text + PDI
