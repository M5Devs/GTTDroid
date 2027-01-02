/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.screens

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.launchSafe
import com.m5dev.gttdroid.domain.formatBytes
import com.m5dev.gttdroid.domain.ltr
import com.m5dev.gttdroid.ui.components.AnimatedBanner
import com.m5dev.gttdroid.ui.components.Banner
import com.m5dev.gttdroid.ui.components.EmptyState
import com.m5dev.gttdroid.ui.components.KeyValueRow
import com.m5dev.gttdroid.ui.components.LtrText
import com.m5dev.gttdroid.ui.components.PrimaryButton
import com.m5dev.gttdroid.ui.components.ProgressPanel
import com.m5dev.gttdroid.ui.components.SecondaryButton
import com.m5dev.gttdroid.ui.components.SectionCard
import com.m5dev.gttdroid.ui.components.StatusPill
import com.m5dev.gttdroid.vm.ObbViewModel

@Composable
fun ObbScreen(vm: ObbViewModel = viewModel()) {
    val ui by vm.ui.collectAsStateWithLifecycle()

    val openArchive = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument(),
    ) { uri -> uri?.let(vm::open) }
    val pickReplacement = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument(),
    ) { uri ->
        val entry = ui.selected
        if (uri != null && entry != null) vm.replace(entry, uri)
    }
    val createExtract = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream"),
    ) { uri ->
        val entry = ui.selected
        if (uri != null && entry != null) vm.extract(entry, uri)
    }
    val createCompact = rememberLauncherForActivityResult(
        ActivityResultContracts.CreateDocument("application/zip"),
    ) { uri -> if (uri != null) vm.compact(uri) }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column {
                Text(
                    text = stringResource(R.string.obb_title),
                    style = MaterialTheme.typography.headlineSmall,
                )
                Text(
                    text = stringResource(R.string.obb_subtitle),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        item { Banner(stringResource(R.string.obb_warn_backup), error = true) }

        item {
            SectionCard(title = stringResource(R.string.obb_archive)) {
                KeyValueRow(
                    label = stringResource(R.string.obb_file),
                    value = ui.label ?: stringResource(R.string.obb_no_archive),
                )
                PrimaryButton(
                    text = stringResource(R.string.obb_pick),
                    onClick = { openArchive.launchSafe(arrayOf("*/*"), vm::pickerFailed) },
                    modifier = Modifier.fillMaxWidth(),
                )
                ui.message?.let { KeyValueRow(stringResource(R.string.obb_result), it) }
            }
        }

        if (ui.busy) {
            item {
                ProgressPanel(
                    progress = ui.progress,
                    label = stringResource(R.string.common_working),
                )
            }
        }
        if (ui.entries.isEmpty() && !ui.busy) {
            item {
                EmptyState(
                    icon = Icons.Default.Build,
                    title = stringResource(R.string.obb_empty_title),
                    body = stringResource(R.string.obb_empty_body),
                    action = stringResource(R.string.obb_pick),
                    onAction = { openArchive.launchSafe(arrayOf("*/*"), vm::pickerFailed) },
                )
            }
        }
        item {
            AnimatedBanner(visible = ui.error != null, text = ui.error ?: "", error = true)
        }

        if (ui.entries.isNotEmpty()) {
            item {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    StatusPill(
                        text = stringResource(R.string.obb_entry_count, ui.entries.size),
                        positive = true,
                    )
                    ui.selected?.let { selected ->
                        StatusPill(text = selected.substringAfterLast('/'), positive = true)
                    }
                }
            }
            item {
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    SecondaryButton(
                        text = stringResource(R.string.obb_replace),
                        onClick = { pickReplacement.launchSafe(arrayOf("*/*"), vm::pickerFailed) },
                        modifier = Modifier.weight(1f),
                        enabled = ui.selected != null && !ui.busy,
                    )
                    SecondaryButton(
                        text = stringResource(R.string.obb_extract),
                        onClick = {
                            createExtract.launchSafe(
                                ui.selected?.substringAfterLast('/') ?: "entry.bin",
                                vm::pickerFailed,
                            )
                        },
                        modifier = Modifier.weight(1f),
                        enabled = ui.selected != null && !ui.busy,
                    )
                }
            }
            item {
                SecondaryButton(
                    text = stringResource(R.string.obb_compact),
                    onClick = { createCompact.launchSafe("compacted.obb", vm::pickerFailed) },
                    modifier = Modifier.fillMaxWidth(),
                    enabled = !ui.busy,
                )
            }
            items(ui.entries, key = { it.name + it.dataOffset }) { entry ->
                val selected = ui.selected == entry.name
                Column(
                    Modifier
                        .fillMaxWidth()
                        .background(
                            if (selected) {
                                MaterialTheme.colorScheme.primary.copy(alpha = 0.12f)
                            } else {
                                MaterialTheme.colorScheme.surface
                            },
                        )
                        .clickable { vm.select(entry.name) }
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                ) {
                    LtrText(
                        text = entry.name,
                        style = MaterialTheme.typography.bodyMedium,
                        maxLines = 1,
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(
                            text = ltr(formatBytes(entry.uncompressedSize)),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                        Text(
                            text = if (entry.isStore) {
                                stringResource(R.string.obb_store)
                            } else {
                                stringResource(R.string.obb_deflated)
                            },
                            style = MaterialTheme.typography.labelSmall,
                            color = if (entry.isStore) {
                                MaterialTheme.colorScheme.secondary
                            } else {
                                MaterialTheme.colorScheme.error
                            },
                        )
                        if (entry.isEncrypted) {
                            Text(
                                text = stringResource(R.string.obb_encrypted),
                                style = MaterialTheme.typography.labelSmall,
                                color = MaterialTheme.colorScheme.error,
                            )
                        }
                    }
                }
            }
        }

        if (ui.busy) {
            item {
                SecondaryButton(
                    text = stringResource(R.string.common_cancel),
                    onClick = vm::cancel,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }
    }
}
