/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.screens

import android.Manifest
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Refresh
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.LifecycleResumeEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.AccessAction
import com.m5dev.gttdroid.data.GamePaths
import com.m5dev.gttdroid.data.ShizukuState
import com.m5dev.gttdroid.data.launchSafe
import com.m5dev.gttdroid.domain.formatBytes
import com.m5dev.gttdroid.domain.isLowStorage
import com.m5dev.gttdroid.domain.ltr
import com.m5dev.gttdroid.ui.components.AnimatedBanner
import com.m5dev.gttdroid.ui.components.Banner
import com.m5dev.gttdroid.ui.components.GttMark
import com.m5dev.gttdroid.ui.components.HeroCard
import com.m5dev.gttdroid.ui.components.KeyValueRow
import com.m5dev.gttdroid.ui.components.LinkButton
import com.m5dev.gttdroid.ui.components.SecondaryButton
import com.m5dev.gttdroid.ui.components.SectionCard
import com.m5dev.gttdroid.ui.components.StatusPill
import com.m5dev.gttdroid.ui.components.StorageAccessCard
import com.m5dev.gttdroid.vm.HomeViewModel

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun HomeScreen(
    onOpenStudio: () -> Unit,
    onOpenCustom: () -> Unit,
    onOpenObb: () -> Unit,
    vm: HomeViewModel = viewModel(),
) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    val game = ui.game
    val requestStorage = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission(),
    ) { vm.markPermissionAsked(); vm.refresh() }
    val gameTree = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { vm.refresh() }

    LifecycleResumeEffect(Unit) {
        vm.refresh()
        onPauseOrDispose { }
    }

    val grant: (AccessAction) -> Unit = { action ->
        when (action) {
            AccessAction.RUNTIME_PERMISSION -> {
                vm.markPermissionAsked()
                requestStorage.launch(Manifest.permission.WRITE_EXTERNAL_STORAGE)
            }
            AccessAction.APP_SETTINGS -> vm.openAppSettings()
            AccessAction.SHIZUKU_INSTALL -> vm.openShizukuInstall()
            AccessAction.SHIZUKU_START -> vm.openShizukuApp()
            AccessAction.SHIZUKU_PERMISSION -> vm.requestShizukuPermission()
            AccessAction.SAF_TREE -> gameTree.launchSafe<android.net.Uri?>(null) { _ -> }
            AccessAction.NONE -> Unit
        }
    }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    GttMark(height = 26)
                    Spacer(Modifier.width(12.dp))
                    Column(Modifier.weight(1f)) {
                        Text(
                            text = stringResource(R.string.app_name),
                            style = MaterialTheme.typography.headlineSmall,
                        )
                        Text(
                            text = stringResource(R.string.home_subtitle),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    StatusPill(ui.version.ifBlank { "gtt-core" }, positive = true)
                    StatusPill(
                        text = if (game?.dataDir != null) {
                            stringResource(R.string.home_game_found)
                        } else {
                            stringResource(R.string.home_game_missing)
                        },
                        positive = game?.dataDir != null,
                    )
                    /* AML only matters once the game is there. */
                    if (game != null) {
                        StatusPill(
                            text = if (game.pluginInstalled) {
                                stringResource(R.string.home_aml_ready)
                            } else {
                                stringResource(R.string.home_aml_missing)
                            },
                            positive = game.pluginInstalled,
                            warning = !game.pluginInstalled,
                        )
                    }
                }
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    StatusPill(
                        text = stringResource(
                            R.string.home_storage_pill,
                            ltr(formatBytes(ui.freeBytes)),
                        ),
                        positive = !isLowStorage(ui.freeBytes),
                        warning = isLowStorage(ui.freeBytes),
                    )
                    LinkButton(stringResource(R.string.home_refresh)) { vm.refreshNow() }
                }
            }
        }

        /* The one action a first-time user should take. */
        item {
            HeroCard(
                title = stringResource(R.string.home_hero_title),
                body = stringResource(R.string.home_hero_body),
                action = stringResource(R.string.home_hero_action),
                onClick = onOpenStudio,
            )
        }

        item {
            SectionCard(title = stringResource(R.string.home_game)) {
                KeyValueRow(
                    label = stringResource(R.string.home_data_dir),
                    value = game?.dataDir ?: stringResource(R.string.home_missing),
                )
                KeyValueRow(
                    label = stringResource(R.string.home_obb_dir),
                    value = when {
                        game?.obbDir != null -> game.obbDir
                        game?.aio == true -> stringResource(R.string.home_obb_not_needed)
                        else -> stringResource(R.string.home_missing)
                    },
                )
                KeyValueRow(
                    label = stringResource(R.string.home_mods_dir),
                    value = game?.modsDir ?: stringResource(R.string.home_missing),
                )
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    StatusPill(
                        text = if (game?.dataDir != null) {
                            stringResource(R.string.home_game_found)
                        } else {
                            stringResource(R.string.home_game_missing)
                        },
                        positive = game?.dataDir != null,
                    )
                    StatusPill(
                        text = if (game?.pluginInstalled == true) {
                            stringResource(R.string.home_plugin_installed)
                        } else {
                            stringResource(R.string.home_plugin_missing)
                        },
                        positive = game?.pluginInstalled == true,
                    )
                }
                if (game != null && game.obbFiles.isNotEmpty()) {
                    Text(
                        text = stringResource(R.string.home_obb_files, game.obbFiles.size),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                /* AIO build (2.11.277+): the station archives live in the APK,
                 * so "no OBB" is the expected state, not a missing install. */
                if (game?.aio == true) {
                    Text(
                        text = stringResource(
                            R.string.home_game_aio,
                            ltr(formatBytes(game.apk?.totalBytes ?: 0L)),
                        ),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
        }

        item {
            val lowStorage = isLowStorage(ui.freeBytes)
            SectionCard(
                title = stringResource(R.string.home_storage),
                highlight = lowStorage,
            ) {
                KeyValueRow(
                    label = stringResource(R.string.home_free),
                    value = formatBytes(ui.freeBytes),
                )
                KeyValueRow(
                    label = stringResource(R.string.home_total),
                    value = formatBytes(ui.totalBytes),
                )
                AnimatedBanner(
                    visible = lowStorage,
                    text = stringResource(
                        R.string.home_low_storage,
                        ltr(formatBytes(ui.freeBytes)),
                    ),
                    warning = true,
                )
            }
        }

        item {
            StorageAccessCard(
                report = ui.access,
                mode = ui.mode,
                onGrant = grant,
                onOpenSettings = vm::openAppSettings,
                onPickTree = { gameTree.launchSafe<android.net.Uri?>(null) { _ -> } },
                onChooseMode = { _ -> /* home is read-only: Radio Studio picks */ },
            )
        }

        item {
            SectionCard(title = stringResource(R.string.home_shizuku)) {
                when (ui.shizuku) {
                    ShizukuState.NOT_NEEDED -> Text(
                        text = stringResource(R.string.home_shizuku_not_needed, vm.androidSdk),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    ShizukuState.NOT_INSTALLED -> {
                        Text(
                            text = stringResource(R.string.home_shizuku_needed),
                            style = MaterialTheme.typography.bodyMedium,
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SecondaryButton(stringResource(R.string.home_shizuku_install)) {
                                vm.openShizukuInstall()
                            }
                            SecondaryButton(stringResource(R.string.home_watch_video)) {
                                vm.openUrl(SHIZUKU_VIDEO)
                            }
                        }
                    }
                    ShizukuState.NOT_RUNNING -> {
                        Text(
                            text = stringResource(R.string.home_shizuku_start),
                            style = MaterialTheme.typography.bodyMedium,
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SecondaryButton(stringResource(R.string.home_shizuku_open)) {
                                vm.openShizukuApp()
                            }
                            SecondaryButton(stringResource(R.string.home_watch_video)) {
                                vm.openUrl(SHIZUKU_VIDEO)
                            }
                        }
                        /* The binder can arrive while the Shizuku app is in the
                         * foreground; a tap here re-runs pingBinder() instead
                         * of waiting for the next resume. */
                        SecondaryButton(stringResource(R.string.home_refresh)) {
                            vm.refreshNow()
                        }
                    }
                    ShizukuState.PERMISSION_NEEDED -> {
                        Text(
                            text = stringResource(R.string.home_shizuku_grant_hint),
                            style = MaterialTheme.typography.bodyMedium,
                        )
                        SecondaryButton(stringResource(R.string.home_shizuku_grant)) {
                            vm.requestShizukuPermission()
                        }
                    }
                    ShizukuState.READY -> StatusPill(
                        text = stringResource(R.string.home_shizuku_ready),
                        positive = true,
                    )
                }
                if (ui.shizuku != ShizukuState.READY) {
                    /* Field-by-field detail: which of the three independent
                     * checks failed. Mirrors the copyable diagnostics. */
                    Text(
                        text = ui.shizukuProbe.describe(),
                        style = MaterialTheme.typography.labelSmall,
                        fontFamily = FontFamily.Monospace,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
        }

        item {
            SectionCard(title = stringResource(R.string.home_quick_actions)) {
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    SecondaryButton(
                        text = stringResource(R.string.nav_custom),
                        onClick = onOpenCustom,
                        modifier = Modifier.weight(1f),
                    )
                    SecondaryButton(
                        text = stringResource(R.string.nav_obb),
                        onClick = onOpenObb,
                        modifier = Modifier.weight(1f),
                    )
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Icon(
                        imageVector = Icons.Default.PlayArrow,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.primary,
                    )
                    Text(
                        text = stringResource(R.string.home_flow),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        maxLines = 3,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Icon(
                        imageVector = Icons.Default.Settings,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.secondary,
                    )
                    Text(
                        text = stringResource(R.string.home_custom_hint),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Icon(
                        imageVector = Icons.Default.Build,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.tertiary,
                    )
                    Text(
                        text = stringResource(R.string.home_obb_hint),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Icon(
                        imageVector = Icons.Default.Refresh,
                        contentDescription = null,
                        tint = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Text(
                        text = stringResource(R.string.home_package, ltr(GamePaths.PACKAGE)),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
        }

        item { Banner(stringResource(R.string.home_no_assets)) }
    }
}

private const val SHIZUKU_VIDEO = "https://shizuku.rikka.app/guide/setup/"

