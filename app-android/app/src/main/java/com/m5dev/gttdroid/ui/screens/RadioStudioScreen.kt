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
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.launchSafe
import com.m5dev.gttdroid.domain.AudioIssue
import com.m5dev.gttdroid.domain.formatBytes
import com.m5dev.gttdroid.ui.components.Banner
import com.m5dev.gttdroid.ui.components.KeyValueRow
import com.m5dev.gttdroid.ui.components.LtrText
import com.m5dev.gttdroid.ui.components.PathField
import com.m5dev.gttdroid.ui.components.PrimaryButton
import com.m5dev.gttdroid.ui.components.ProgressPanel
import com.m5dev.gttdroid.ui.components.QuickPathPicks
import com.m5dev.gttdroid.ui.components.SectionCard
import com.m5dev.gttdroid.ui.components.SecondaryButton
import com.m5dev.gttdroid.ui.components.StatusPill
import com.m5dev.gttdroid.domain.ltr
import com.m5dev.gttdroid.vm.RadioStudioViewModel
import com.m5dev.gttdroid.vm.TrackRow

@Composable
fun RadioStudioScreen(vm: RadioStudioViewModel = viewModel()) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    var path by rememberSaveable { mutableStateOf(ui.sourcePath) }

    LaunchedEffect(Unit) { vm.onOpen() }

    LaunchedEffect(ui.sourcePath) {
        if (ui.sourcePath.isNotBlank()) path = ui.sourcePath
    }

    val pickFolder = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { uri -> uri?.let(vm::importTree) }
    val exportFolder = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { uri -> uri?.let(vm::exportToTree) }

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column {
                Text(
                    text = stringResource(R.string.studio_title),
                    style = MaterialTheme.typography.headlineSmall,
                )
                Text(
                    text = stringResource(R.string.studio_subtitle),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        item {
            SectionCard(title = stringResource(R.string.studio_source)) {
                PathField(
                    label = stringResource(R.string.studio_path_label),
                    value = path,
                    onValueChange = { path = it },
                )
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    SecondaryButton(
                        text = stringResource(R.string.studio_pick_folder),
                        onClick = { pickFolder.launchSafe(null, vm::pickerFailed) },
                        modifier = Modifier.weight(1f),
                    )
                    SecondaryButton(
                        text = stringResource(R.string.studio_scan),
                        onClick = { vm.scan(path) },
                        modifier = Modifier.weight(1f),
                        enabled = path.isNotBlank() && !ui.busy,
                    )
                }
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    SecondaryButton(
                        text = stringResource(R.string.common_check_path),
                        onClick = { vm.validatePath(path) },
                        modifier = Modifier.weight(1f),
                        enabled = path.isNotBlank(),
                    )
                    ui.pathReport?.let { report ->
                        StatusPill(
                            text = ltr(report.message),
                            positive = report.audioFiles > 0,
                        )
                    }
                }
                QuickPathPicks(
                    onPick = { picked ->
                        path = picked
                        vm.usePath(picked)
                    },
                )
                if (ui.pickerFallback) {
                    Banner(stringResource(R.string.picker_fallback_notice), warning = true)
                }
                Text(
                    text = stringResource(R.string.studio_import_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        ui.diff?.let { diff ->
            item {
                if (diff.changed) {
                    SectionCard {
                        Text(
                            text = if (diff.baseline) {
                                stringResource(
                                    R.string.studio_changes_baseline,
                                    diff.tracks.size,
                                )
                            } else {
                                stringResource(
                                    R.string.studio_changes,
                                    diff.added.size,
                                    diff.removed.size,
                                    diff.modified.size,
                                )
                            },
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.primary,
                        )
                        SecondaryButton(
                            text = stringResource(R.string.studio_update_radio),
                            onClick = vm::updateRadio,
                            modifier = Modifier.fillMaxWidth(),
                            enabled = !ui.busy && !ui.checking,
                        )
                    }
                } else {
                    Text(
                        text = stringResource(R.string.studio_up_to_date),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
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

        ui.error?.let { message -> item { Banner(message, error = true) } }
        ui.message?.let { message ->
            if (ui.error == null) item { Banner(message) }
        }

        if (ui.tracks.isNotEmpty()) {
            item {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    StatusPill(
                        text = stringResource(R.string.studio_track_count, ui.tracks.size),
                        positive = true,
                    )
                    StatusPill(
                        text = ltr(formatBytes(ui.tracks.sumOf { it.info.size })),
                        positive = true,
                    )
                }
            }
            items(ui.tracks, key = { it.info.path }) { row -> TrackItem(row) }
        } else if (!ui.busy && ui.sourcePath.isNotBlank()) {
            item { Banner(stringResource(R.string.studio_no_tracks), error = true) }
        }

        if (ui.warnings.isNotEmpty()) {
            item {
                SectionCard(title = stringResource(R.string.studio_warnings)) {
                    ui.warnings.take(20).forEach { warning ->
                        Text(
                            text = warning,
                            style = MaterialTheme.typography.bodyMedium,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
            }
        }

        item {
            SectionCard(title = stringResource(R.string.studio_output)) {
                PrimaryButton(
                    text = stringResource(R.string.studio_pack),
                    onClick = vm::pack,
                    modifier = Modifier.fillMaxWidth(),
                    enabled = ui.tracks.isNotEmpty() && !ui.busy,
                )
                ui.outputPath?.let { output ->
                    KeyValueRow(stringResource(R.string.studio_osw), output)
                    ui.idxPath?.let { KeyValueRow(stringResource(R.string.studio_idx), it) }
                    ui.outcome?.let { outcome ->
                        KeyValueRow(
                            stringResource(R.string.studio_packed),
                            stringResource(
                                R.string.studio_packed_value,
                                outcome.count,
                                formatBytes(outcome.bytes),
                            ),
                        )
                    }
                    Row(
                        Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        SecondaryButton(
                            text = stringResource(R.string.studio_export),
                            onClick = { exportFolder.launchSafe(null, vm::pickerFailed) },
                            modifier = Modifier.weight(1f),
                            enabled = !ui.busy,
                        )
                        if (ui.backupPath != null) {
                            SecondaryButton(
                                text = stringResource(R.string.studio_restore),
                                onClick = vm::restoreBackup,
                                modifier = Modifier.weight(1f),
                                enabled = !ui.busy,
                            )
                        }
                    }
                    Text(
                        text = stringResource(R.string.studio_backup_hint),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
                if (ui.busy) {
                    SecondaryButton(
                        text = stringResource(R.string.common_cancel),
                        onClick = vm::cancel,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }
        }
    }
}

@Composable
private fun TrackItem(row: TrackRow) {
    SectionCard {
        LtrText(
            text = row.info.name,
            style = MaterialTheme.typography.titleMedium,
            maxLines = 2,
        )
        LtrText(
            text = formatBytes(row.info.size),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            maxLines = 1,
        )
        if (row.issues.isNotEmpty()) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                row.issues.take(3).forEach { issue ->
                    StatusPill(text = issueLabel(issue), positive = issue == AudioIssue.VBR)
                }
            }
        }
    }
}

@Composable
private fun issueLabel(issue: AudioIssue): String = when (issue) {
    AudioIssue.NOT_AUDIO -> stringResource(R.string.issue_not_audio)
    AudioIssue.STEREO -> stringResource(R.string.issue_stereo)
    AudioIssue.ID3_TAG -> stringResource(R.string.issue_id3)
    AudioIssue.NO_FRAME -> stringResource(R.string.issue_no_frame)
    AudioIssue.VBR -> stringResource(R.string.issue_vbr)
    AudioIssue.WAV_NOT_SFX -> stringResource(R.string.issue_wav_name)
}
