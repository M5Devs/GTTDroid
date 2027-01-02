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

import android.content.pm.PackageManager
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

    /** "Deny and don't ask again": the grant button would do nothing. */
    fun shouldShowRequestPermissionRationale(): Boolean =
        runCatching { Shizuku.shouldShowRequestPermissionRationale() }.getOrDefault(false)

    /** 0 for root, 2000 for ADB. Diagnostics only. */
    fun uid(): Int = runCatching { Shizuku.getUid() }.getOrDefault(-1)

    /*
     * Binder lifecycle. Shizuku's binder is delivered by
     * `rikka.shizuku.ShizukuProvider` (declared in AndroidManifest.xml); until
     * it arrives pingBinder() is false however alive the Shizuku app is. The
     * sticky listener fires immediately when the binder is already there, which
     * is what keeps the UI off a frozen NOT_RUNNING.
     */
    private var watcher: ((ShizukuEvent) -> Unit)? = null

    private val received = Shizuku.OnBinderReceivedListener {
        watcher?.invoke(ShizukuEvent.BINDER_RECEIVED)
    }

    private val dead = Shizuku.OnBinderDeadListener {
        watcher?.invoke(ShizukuEvent.BINDER_DEAD)
    }

    private val permission = Shizuku.OnRequestPermissionResultListener { _, grantResult ->
        watcher?.invoke(
            if (grantResult == PackageManager.PERMISSION_GRANTED) {
                ShizukuEvent.PERMISSION_GRANTED
            } else {
                ShizukuEvent.PERMISSION_DENIED
            },
        )
    }

    /** Registers all three listeners once; a second call swaps the callback. */
    fun watch(onEvent: (ShizukuEvent) -> Unit) {
        watcher = onEvent
        Shizuku.addBinderReceivedListenerSticky(received)
        Shizuku.addBinderDeadListener(dead)
        Shizuku.addRequestPermissionResultListener(permission)
    }

    /** Removes the same instances [watch] added. Safe to call twice. */
    fun unwatch() {
        watcher = null
        runCatching { Shizuku.removeBinderReceivedListener(received) }
        runCatching { Shizuku.removeBinderDeadListener(dead) }
        runCatching { Shizuku.removeRequestPermissionResultListener(permission) }
    }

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
