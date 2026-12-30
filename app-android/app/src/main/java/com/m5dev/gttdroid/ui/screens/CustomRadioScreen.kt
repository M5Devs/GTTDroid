/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.screens

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.launchSafe
import com.m5dev.gttdroid.ui.components.Banner
import com.m5dev.gttdroid.ui.components.KeyValueRow
import com.m5dev.gttdroid.ui.components.PathField
import com.m5dev.gttdroid.ui.components.PrimaryButton
import com.m5dev.gttdroid.ui.components.ProgressPanel
import com.m5dev.gttdroid.ui.components.QuickPathPicks
import com.m5dev.gttdroid.ui.components.SectionCard
import com.m5dev.gttdroid.ui.components.SecondaryButton
import com.m5dev.gttdroid.ui.components.StatusPill
import com.m5dev.gttdroid.domain.ltr
import com.m5dev.gttdroid.vm.CustomRadioViewModel

@Composable
fun CustomRadioScreen(
    onUseStudio: () -> Unit = {},
    vm: CustomRadioViewModel = viewModel(),
) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    val config = ui.config

    val pickFolder = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { uri -> uri?.let(vm::importFolder) }
    val pickIcon = rememberLauncherForActivityResult(
        ActivityResultContracts.GetContent(),
    ) { uri -> uri?.let(vm::setIcon) }
    val exportIni = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("text/plain"),
    ) { uri -> uri?.let(vm::exportTo) }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = stringResource(R.string.custom_title),
                    style = MaterialTheme.typography.headlineSmall,
                )
                Text(
                    text = stringResource(R.string.custom_tagline),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Text(
                    text = stringResource(R.string.custom_subtitle),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        if (!ui.pluginInstalled) {
            item {
                SectionCard(title = stringResource(R.string.custom_aml_missing_title)) {
                    Text(
                        text = stringResource(R.string.custom_aml_missing_body),
                        style = MaterialTheme.typography.bodyMedium,
                    )
                    PrimaryButton(
                        text = stringResource(R.string.custom_use_studio),
                        onClick = onUseStudio,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }
        }

        item {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                StatusPill(
                    text = if (ui.pluginInstalled) {
                        stringResource(R.string.home_plugin_installed)
                    } else {
                        stringResource(R.string.home_plugin_missing)
                    },
                    positive = ui.pluginInstalled,
                )
                StatusPill(text = ltr("gtt_radio.ini"), positive = true)
            }
        }

        item {
            SectionCard(title = stringResource(R.string.custom_station)) {
                PathField(
                    label = stringResource(R.string.custom_station_name),
                    value = config.stationName,
                    onValueChange = { value -> vm.update { it.copy(stationName = value) } },
                )
                PathField(
                    label = stringResource(R.string.custom_folder),
                    value = config.folder,
                    onValueChange = { value -> vm.update { it.copy(folder = value) } },
                )
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    SecondaryButton(
                        text = stringResource(R.string.custom_import_folder),
                        onClick = { pickFolder.launchSafe(null, vm::pickerFailed) },
                        modifier = Modifier.weight(1f),
                        enabled = !ui.busy,
                    )
                    SecondaryButton(
                        text = stringResource(R.string.common_check_path),
                        onClick = { vm.validatePath() },
                        modifier = Modifier.weight(1f),
                        enabled = !ui.busy,
                    )
                }
                ui.pathReport?.let { report ->
                    StatusPill(
                        text = ltr(report.message),
                        positive = report.audioFiles > 0,
                    )
                }
                QuickPathPicks(onPick = vm::usePath)
                if (ui.pickerFallback) {
                    Banner(stringResource(R.string.picker_fallback_notice), warning = true)
                }
                Text(
                    text = stringResource(R.string.custom_path_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        text = stringResource(R.string.custom_icon),
                        style = MaterialTheme.typography.bodyMedium,
                        modifier = Modifier.weight(1f),
                    )
                    SecondaryButton(
                        text = stringResource(R.string.custom_pick_icon),
                        onClick = { pickIcon.launchSafe("image/*", vm::pickerFailed) },
                        enabled = !ui.busy,
                    )
                }
                if (config.icon.isNotBlank()) {
                    KeyValueRow(stringResource(R.string.custom_icon_path), config.icon)
                }
            }
        }

        item {
            SectionCard(title = stringResource(R.string.custom_playback)) {
                Text(
                    text = stringResource(R.string.custom_volume, config.volume),
                    style = MaterialTheme.typography.bodyMedium,
                )
                Slider(
                    value = config.volume.toFloat(),
                    onValueChange = { value -> vm.update { it.copy(volume = value.toInt()) } },
                    valueRange = 0f..100f,
                    steps = 0,
                )
                /* Playback mode chips own the shuffle flag; there is no second
                 * switch for it, so the two can never disagree. */
                Text(
                    text = stringResource(R.string.custom_playback_mode),
                    style = MaterialTheme.typography.bodyMedium,
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    listOf(
                        "random" to R.string.custom_mode_random,
                        "sequential" to R.string.custom_mode_sequential,
                        "radio" to R.string.custom_mode_radio,
                    ).forEach { (value, label) ->
                        FilterChip(
                            selected = config.playback == value,
                            onClick = {
                                vm.update {
                                    it.copy(playback = value, shuffle = value == "random")
                                }
                            },
                            label = { Text(stringResource(label)) },
                        )
                    }
                }
                Text(
                    text = stringResource(R.string.custom_playback_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
                ToggleRow(
                    label = stringResource(R.string.custom_recursive),
                    checked = config.recursive,
                    onChange = { value -> vm.update { it.copy(recursive = value) } },
                )
                ToggleRow(
                    label = stringResource(R.string.custom_enabled),
                    checked = config.enabled,
                    onChange = { value -> vm.update { it.copy(enabled = value) } },
                )
                ToggleRow(
                    label = stringResource(R.string.custom_autostart),
                    checked = config.autostart,
                    onChange = { value -> vm.update { it.copy(autostart = value) } },
                )
                Text(
                    text = stringResource(R.string.custom_mode),
                    style = MaterialTheme.typography.bodyMedium,
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    FilterChip(
                        selected = config.mode == "custom",
                        onClick = { vm.update { it.copy(mode = "custom") } },
                        label = { Text(stringResource(R.string.custom_mode_custom)) },
                    )
                    FilterChip(
                        selected = config.mode == "replace",
                        onClick = { vm.update { it.copy(mode = "replace") } },
                        label = { Text(stringResource(R.string.custom_mode_replace)) },
                    )
                }
                Text(
                    text = stringResource(R.string.custom_mode_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        if (ui.busy) {
            item { ProgressPanel(progress = null, label = stringResource(R.string.common_working)) }
        }
        ui.error?.let { item { Banner(it, error = true) } }
        ui.message?.let { message ->
            if (ui.error == null) item { Banner(message) }
        }

        item {
            SectionCard(title = stringResource(R.string.custom_install)) {
                PrimaryButton(
                    text = stringResource(R.string.custom_save),
                    onClick = vm::save,
                    modifier = Modifier.fillMaxWidth(),
                    enabled = !ui.busy,
                )
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    SecondaryButton(
                        text = stringResource(R.string.custom_install_game),
                        onClick = vm::installToGame,
                        modifier = Modifier.weight(1f),
                        enabled = !ui.busy,
                    )
                    SecondaryButton(
                        text = stringResource(R.string.custom_install_shizuku),
                        onClick = vm::installWithShizuku,
                        modifier = Modifier.weight(1f),
                        enabled = !ui.busy,
                    )
                }
                SecondaryButton(
                    text = stringResource(R.string.custom_export),
                    onClick = { exportIni.launchSafe("gtt_radio.ini", vm::pickerFailed) },
                    modifier = Modifier.fillMaxWidth(),
                    enabled = !ui.busy,
                )
                KeyValueRow(stringResource(R.string.custom_local_file), ui.iniPath)
                ui.modsDir?.let { KeyValueRow(stringResource(R.string.home_mods_dir), it) }
            }
        }
    }
}

@Composable
private fun ToggleRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(
        Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = label,
            style = MaterialTheme.typography.bodyMedium,
            modifier = Modifier.weight(1f),
        )
        Switch(checked = checked, onCheckedChange = onChange)
    }
}
