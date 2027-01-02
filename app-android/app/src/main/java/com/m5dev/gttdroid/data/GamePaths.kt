/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import java.io.File

data class GameStatus(
    val dataDir: String?,
    val obbDir: String?,
    val modsDir: String?,
    val pluginInstalled: Boolean,
    val obbFiles: List<String>,
    val accessible: Boolean,
    /** The installed package, when the caller could ask the package manager. */
    val apk: GameInstall? = null,
) {
    /**
     * AIO build: a big APK and no OBB at all. The audio lives in the APK, so a
     * missing `main.*.obb` is the normal state, not a broken install.
     */
    val aio: Boolean get() = apk?.aio == true && obbFiles.isEmpty()
}

object GamePaths {
    const val PACKAGE = "com.rockstargames.gtasa"

    fun dataDirCandidates(): List<String> = listOf(
        "/storage/emulated/0/Android/data/$PACKAGE",
        "/sdcard/Android/data/$PACKAGE",
        "/storage/emulated/0/Android/obb/$PACKAGE",
    )

    fun modsDirCandidates(): List<String> = listOf(
        "/storage/emulated/0/Android/data/$PACKAGE/mods",
        "/sdcard/Android/data/$PACKAGE/mods",
        "/storage/emulated/0/AMLMods/gtasa",
        "/sdcard/AMLMods/gtasa",
    )

    fun isPluginLibrary(name: String): Boolean =
        name.startsWith("libgttradio") && name.endsWith(".so")

    fun detect(apk: GameInstall? = null): GameStatus {
        val dataDir = dataDirCandidates().firstOrNull { File(it).isDirectory }
        val obbDir = listOf(
            "/storage/emulated/0/Android/obb/$PACKAGE",
            "/sdcard/Android/obb/$PACKAGE",
        ).firstOrNull { File(it).isDirectory }
        val modsDir = modsDirCandidates().firstOrNull { File(it).isDirectory }

        val plugin = modsDirCandidates().any { dir ->
            File(dir).listFiles()?.any { isPluginLibrary(it.name) } == true
        }
        val obbs = obbDir?.let { dir ->
            File(dir).listFiles()
                ?.filter { it.isFile && it.name.endsWith(".obb", ignoreCase = true) }
                ?.sortedBy { it.name }
                ?.map { it.absolutePath }
                ?: emptyList()
        } ?: emptyList()

        return GameStatus(
            dataDir = dataDir,
            obbDir = obbDir,
            modsDir = modsDir,
            pluginInstalled = plugin,
            obbFiles = obbs,
            accessible = dataDir != null && File(dataDir).canRead(),
            apk = apk,
        )
    }
}
