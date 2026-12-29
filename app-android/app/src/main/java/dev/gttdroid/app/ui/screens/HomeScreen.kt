/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package dev.gttdroid.app.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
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
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import dev.gttdroid.app.R
import dev.gttdroid.app.data.GamePaths
import dev.gttdroid.app.data.ShizukuState
import dev.gttdroid.app.domain.formatBytes
import dev.gttdroid.app.ui.components.Banner
import dev.gttdroid.app.ui.components.KeyValueRow
import dev.gttdroid.app.ui.components.LinkButton
import dev.gttdroid.app.ui.components.PrimaryButton
import dev.gttdroid.app.ui.components.SectionCard
import dev.gttdroid.app.ui.components.SecondaryButton
import dev.gttdroid.app.ui.components.StatusPill
import dev.gttdroid.app.vm.HomeViewModel

@Composable
fun HomeScreen(
    onOpenStudio: () -> Unit,
    onOpenCustom: () -> Unit,
    onOpenObb: () -> Unit,
    vm: HomeViewModel = viewModel(),
) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    val game = ui.game

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column {
                Text(
                    text = stringResource(R.string.app_name),
                    style = MaterialTheme.typography.headlineLarge,
                )
                Text(
                    text = stringResource(R.string.home_subtitle),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Row(
                    Modifier.padding(top = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    StatusPill(ui.version.ifBlank { "gtt-core" }, positive = true)
                    LinkButton(stringResource(R.string.home_refresh)) { vm.refresh() }
                }
            }
        }

        item {
            SectionCard(title = stringResource(R.string.home_game)) {
                KeyValueRow(
                    label = stringResource(R.string.home_data_dir),
                    value = game?.dataDir ?: stringResource(R.string.home_missing),
                )
                KeyValueRow(
                    label = stringResource(R.string.home_obb_dir),
                    value = game?.obbDir ?: stringResource(R.string.home_missing),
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
            }
        }

        item {
            SectionCard(title = stringResource(R.string.home_storage)) {
                KeyValueRow(
                    label = stringResource(R.string.home_free),
                    value = formatBytes(ui.freeBytes),
                )
                KeyValueRow(
                    label = stringResource(R.string.home_total),
                    value = formatBytes(ui.totalBytes),
                )
                if (ui.freeBytes in 1..(512L * 1024 * 1024)) {
                    Banner(stringResource(R.string.home_low_storage), error = true)
                }
            }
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
            }
        }

        item {
            SectionCard(title = stringResource(R.string.home_quick_actions)) {
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    PrimaryButton(
                        text = stringResource(R.string.nav_studio),
                        onClick = onOpenStudio,
                        modifier = Modifier.weight(1f),
                    )
                    PrimaryButton(
                        text = stringResource(R.string.nav_custom),
                        onClick = onOpenCustom,
                        modifier = Modifier.weight(1f),
                    )
                }
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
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
                        text = stringResource(R.string.home_package, GamePaths.PACKAGE),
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
