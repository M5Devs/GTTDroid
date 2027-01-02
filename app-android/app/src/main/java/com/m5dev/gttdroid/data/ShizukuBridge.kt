/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The only file in the app that references the Shizuku client classes.
 *
 * `dev.rikka.shizuku:*` declares minSdk 23/24 while the app supports API 21,
 * so the manifest overrides that floor (tools:overrideLibrary). Overriding it
 * is only safe because nothing here is ever loaded below API 29: every entry
 * point in [ShizukuSupport] checks Build.VERSION.SDK_INT before calling into
 * this object, and the JVM resolves the rikka.* types lazily on first use.
 * Keep every `rikka.` import inside this file.
 */

package com.m5dev.gttdroid.data

import androidx.annotation.RequiresApi
import rikka.shizuku.Shizuku
import java.lang.reflect.Method

/** Shizuku client calls. Never touch this below [ShizukuSupport.MIN_SDK]. */
@RequiresApi(ShizukuSupport.MIN_SDK)
internal object ShizukuBridge {

    fun pingBinder(): Boolean = Shizuku.pingBinder()

    fun isPreV11(): Boolean = Shizuku.isPreV11()

    fun checkSelfPermission(): Int = Shizuku.checkSelfPermission()

    fun requestPermission(requestCode: Int) = Shizuku.requestPermission(requestCode)

    /*
     * Shizuku 13.x keeps newProcess() private in its client API, so the shell
     * bridge is resolved once through reflection.
     */
    val newProcess: Method? by lazy {
        runCatching {
            Shizuku::class.java
                .getDeclaredMethod(
                    "newProcess",
                    Array<String>::class.java,
                    Array<String>::class.java,
                    String::class.java,
                )
                .apply { isAccessible = true }
        }.getOrNull()
    }
}
