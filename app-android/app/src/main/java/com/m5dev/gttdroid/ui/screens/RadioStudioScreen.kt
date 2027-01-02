/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.screens

import android.Manifest
import android.content.Context
import android.content.Intent
import android.os.Build
import android.widget.Toast
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateContentSize
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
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
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.List
import androidx.compose.material3.Checkbox
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.LifecycleResumeEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.AccessAction
import com.m5dev.gttdroid.data.GameApk
import com.m5dev.gttdroid.data.GamePaths
import com.m5dev.gttdroid.data.PathStatus
import com.m5dev.gttdroid.data.RadioInstaller
import com.m5dev.gttdroid.data.launchSafe
import com.m5dev.gttdroid.domain.AudioFormat
import com.m5dev.gttdroid.domain.AudioIssue
import com.m5dev.gttdroid.domain.AudioMatch
import com.m5dev.gttdroid.domain.AudioTarget
import com.m5dev.gttdroid.domain.GTA_STATIONS
import com.m5dev.gttdroid.domain.TrackState
import com.m5dev.gttdroid.domain.formatBytes
import com.m5dev.gttdroid.domain.ltr
import com.m5dev.gttdroid.domain.problem
import com.m5dev.gttdroid.domain.stationOrDefault
import com.m5dev.gttdroid.ui.components.AnimatedBanner
import com.m5dev.gttdroid.ui.components.Banner
import com.m5dev.gttdroid.ui.components.EmptyState
import com.m5dev.gttdroid.ui.components.GttMark
import com.m5dev.gttdroid.ui.components.KeyValueRow
import com.m5dev.gttdroid.ui.components.LinkButton
import com.m5dev.gttdroid.ui.components.LtrText
import com.m5dev.gttdroid.ui.components.PathField
import com.m5dev.gttdroid.ui.components.PrimaryButton
import com.m5dev.gttdroid.ui.components.ProgressPanel
import com.m5dev.gttdroid.ui.components.QuickPathPicks
import com.m5dev.gttdroid.ui.components.SecondaryButton
import com.m5dev.gttdroid.ui.components.SectionCard
import com.m5dev.gttdroid.ui.components.StatusPill
import com.m5dev.gttdroid.ui.components.StorageAccessCard
import com.m5dev.gttdroid.vm.ApplySuccess
import com.m5dev.gttdroid.vm.RadioStudioViewModel
import com.m5dev.gttdroid.vm.TrackRow

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun RadioStudioScreen(vm: RadioStudioViewModel = viewModel()) {
    val ui by vm.ui.collectAsStateWithLifecycle()
    val context = LocalContext.current
    val haptics = LocalHapticFeedback.current
    var path by rememberSaveable { mutableStateOf(ui.sourcePath) }
    var advancedOpen by rememberSaveable { mutableStateOf(false) }

    LaunchedEffect(Unit) { vm.onOpen() }

    LaunchedEffect(ui.sourcePath) {
        if (ui.sourcePath.isNotBlank()) path = ui.sourcePath
    }

    /* A tiny tactile confirmation for a finished install or a restore. */
    LaunchedEffect(ui.success, ui.message) {
        val confirmed = ui.success != null || (ui.message != null && ui.error == null)
        if (confirmed) {
            haptics.performHapticFeedback(HapticFeedbackType.LongPress)
        }
    }

    val pickFolder = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { uri -> uri?.let(vm::importTree) }
    val pickFiles = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenMultipleDocuments(),
    ) { uris -> if (uris.isNotEmpty()) vm.importFiles(uris) }
    val exportFolder = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { uri -> uri?.let(vm::exportToTree) }
    val gameTree = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocumentTree(),
    ) { uri -> uri?.let(vm::setGameTree) }
    val requestStorage = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission(),
    ) { vm.markPermissionAsked(); vm.refreshAccess() }

    /* Coming back from Settings or Shizuku must re-check, or the card lies. */
    LifecycleResumeEffect(Unit) {
        vm.refreshAccess()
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
            AccessAction.SAF_TREE -> gameTree.launchSafe(null, vm::pickerFailed)
            AccessAction.NONE -> Unit
        }
    }

    val station = stationOrDefault(ui.stationCode)
    val stationName = stringResource(station.nameRes)

    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    GttMark(height = 18)
                    Spacer(Modifier.width(10.dp))
                    Text(
                        text = stringResource(R.string.studio_title),
                        style = MaterialTheme.typography.headlineSmall,
                    )
                }
                /* The one line that separates this tab from Custom Radio. */
                StatusPill(text = stringResource(R.string.studio_tagline), positive = true)
                Text(
                    text = stringResource(R.string.studio_subtitle),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        ui.success?.let { success ->
            item {
                AnimatedVisibility(
                    visible = true,
                    enter = fadeIn() + expandVertically(),
                ) {
                    SuccessCard(
                        stationName = stringResource(stationOrDefault(success.stationCode).nameRes),
                        success = success,
                        onOpenGame = { openGame(context) },
                        onRestore = vm::restore,
                        onDismiss = vm::clearSuccess,
                    )
                }
            }
        }

        if (ui.access == null || !ui.access!!.write.ok || ui.needsGameAccess) {
            item {
                StorageAccessCard(
                    report = ui.access,
                    mode = ui.mode,
                    onGrant = grant,
                    onOpenSettings = vm::openAppSettings,
                    onPickTree = { gameTree.launchSafe(null, vm::pickerFailed) },
                    onChooseMode = vm::chooseMode,
                )
            }
        }
        if (ui.needsGameAccess) {
            item {
                SectionCard(title = stringResource(R.string.game_access_title)) {
                    Text(
                        text = stringResource(R.string.game_access_body),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    SecondaryButton(
                        text = stringResource(R.string.game_access_button),
                        onClick = { gameTree.launchSafe(null, vm::pickerFailed) },
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
            }
        }

        /* Step 1: the music folder. */
        item {
            SectionCard(title = stringResource(R.string.studio_step1)) {
                PathField(
                    label = stringResource(R.string.studio_path_label),
                    value = path,
                    onValueChange = { path = it },
                )
                PrimaryButton(
                    text = stringResource(R.string.studio_pick_files),
                    onClick = { pickFiles.launchSafe(arrayOf("audio/*"), vm::pickerFailed) },
                    modifier = Modifier.fillMaxWidth(),
                    enabled = !ui.busy,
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
                ui.pathReport?.let { report ->
                    StatusPill(
                        text = pathStatusText(report.status, report.audioFiles),
                        positive = report.status == PathStatus.OK,
                    )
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
                if (ui.tracks.isNotEmpty()) {
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        StatusPill(
                            text = pluralStringResource(
                                R.plurals.tracks_count,
                                ui.selectedRows.size,
                                ui.selectedRows.size,
                            ),
                            positive = ui.selectedRows.isNotEmpty(),
                        )
                        StatusPill(
                            text = ltr(formatBytes(ui.selectedBytes)),
                            positive = ui.selectedRows.isNotEmpty(),
                        )
                    }
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        LinkButton(
                            text = stringResource(R.string.tracks_select_all),
                            onClick = vm::selectAllTracks,
                        )
                        LinkButton(
                            text = stringResource(R.string.tracks_select_none),
                            onClick = vm::selectNoneTracks,
                        )
                        Text(
                            text = stringResource(R.string.tracks_select_note),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                    if (ui.cleanedCount > 0) {
                        Text(
                            text = stringResource(R.string.tracks_cleaned_note, ui.cleanedCount),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
                Text(
                    text = stringResource(R.string.studio_import_hint),
                    style = MaterialTheme.typography.labelSmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        if (ui.tracks.isNotEmpty()) {
            items(ui.tracks, key = { it.info.path }) { row ->
                TrackItem(
                    row = row,
                    selected = row.info.path in ui.selected,
                    enabled = !ui.busy,
                    onToggle = { vm.toggleTrack(row.info.path) },
                )
            }
        } else if (!ui.busy) {
            item {
                EmptyState(
                    icon = Icons.AutoMirrored.Filled.List,
                    title = stringResource(R.string.studio_empty_title),
                    body = if (ui.sourcePath.isNotBlank()) {
                        stringResource(R.string.studio_no_tracks)
                    } else {
                        stringResource(R.string.studio_empty_body)
                    },
                    action = stringResource(R.string.studio_pick_files),
                    onAction = { pickFiles.launchSafe(arrayOf("audio/*"), vm::pickerFailed) },
                )
            }
        }

        /* Step 2: the station. */
        item {
            SectionCard(title = stringResource(R.string.studio_step2)) {
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    GTA_STATIONS.forEach { candidate ->
                        val custom = candidate.code in ui.installedStations
                        FilterChip(
                            selected = candidate.code == ui.stationCode,
                            onClick = { vm.selectStation(candidate.code) },
                            enabled = !ui.busy,
                            label = {
                                Column {
                                    Text(stringResource(candidate.nameRes))
                                    Text(
                                        text = if (custom) {
                                            stringResource(R.string.station_badge_custom)
                                        } else {
                                            stringResource(R.string.station_badge_original)
                                        },
                                        style = MaterialTheme.typography.labelSmall,
                                        color = if (custom) {
                                            MaterialTheme.colorScheme.secondary
                                        } else {
                                            MaterialTheme.colorScheme.onSurfaceVariant
                                        },
                                    )
                                }
                            },
                        )
                    }
                }
                if (station.recommended) {
                    StatusPill(text = stringResource(R.string.station_recommended), positive = true)
                }
            }
        }

        /* Step 3: install. */
        item {
            SectionCard(title = stringResource(R.string.studio_step3), highlight = ui.busy) {
                ui.space?.let { space ->
                    Text(
                        text = stringResource(
                            R.string.apply_space,
                            ltr(formatBytes(space.neededBytes)),
                            ltr(formatBytes(space.freeBytes)),
                        ),
                        style = MaterialTheme.typography.bodyMedium,
                        color = if (space.ok) {
                            MaterialTheme.colorScheme.onSurfaceVariant
                        } else {
                            MaterialTheme.colorScheme.error
                        },
                    )
                    if (!space.ok) {
                        Text(
                            text = stringResource(R.string.apply_space_short),
                            style = MaterialTheme.typography.labelSmall,
                            color = MaterialTheme.colorScheme.error,
                        )
                    }
                }
                PrimaryButton(
                    text = stringResource(R.string.apply_button, stationName),
                    onClick = vm::apply,
                    modifier = Modifier.fillMaxWidth(),
                    enabled = ui.tracks.isNotEmpty() && !ui.busy &&
                        (ui.space?.ok != false) && (ui.mode != null || ui.access == null),
                )
                if (ui.busy) {
                    stageLabel(ui.stage, ui.audioMatch.needsConversion)?.let { label ->
                        ProgressPanel(progress = ui.progress, label = label)
                    }
                    SecondaryButton(
                        text = stringResource(R.string.common_cancel),
                        onClick = vm::cancel,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }
                if (station.code in ui.installedStations) {
                    SecondaryButton(
                        text = stringResource(R.string.restore_radio),
                        onClick = vm::restore,
                        modifier = Modifier.fillMaxWidth(),
                        enabled = !ui.busy,
                    )
                }
            }
        }

        ui.errorKey?.let { failure ->
            item {
                AnimatedBanner(
                    visible = true,
                    error = false,
                    warning = true,
                    text = when (failure) {
                        /* The native refusal, in the banner: "not found" must
                         * not stand in for "found but unreadable". */
                        RadioInstaller.Failure.NO_ORIGINAL -> ui.errorReason?.let { reason ->
                            stringResource(R.string.err_no_original_reason, ltr(reason))
                        } ?: stringResource(
                            R.string.err_no_original,
                            ltr("files/audio/STREAMS"),
                            ltr("main.*.obb"),
                        )
                        RadioInstaller.Failure.PERMISSION ->
                            stringResource(R.string.err_permission, Build.VERSION.SDK_INT)
                        RadioInstaller.Failure.BLOCKED ->
                            stringResource(R.string.err_blocked, Build.VERSION.SDK_INT)
                        RadioInstaller.Failure.SHIZUKU -> stringResource(R.string.err_shizuku)
                        RadioInstaller.Failure.WRITE_FAILED -> stringResource(R.string.err_write_failed)
                        RadioInstaller.Failure.NO_SPACE -> stringResource(
                            R.string.err_no_space,
                            ltr(formatBytes(ui.space?.neededBytes ?: 0L)),
                            ltr(formatBytes(ui.space?.freeBytes ?: 0L)),
                        )
                    },
                )
            }
        }
        /* The exact target/OS/permission/errno lines, folded away by default. */
        ui.diagnostics?.let { details ->
            item {
                var open by rememberSaveable { mutableStateOf(false) }
                SecondaryButton(
                    text = (if (open) "\u2212 " else "+ ") + stringResource(R.string.access_details),
                    onClick = { open = !open },
                    modifier = Modifier.fillMaxWidth(),
                )
                AnimatedVisibility(
                    visible = open,
                    enter = fadeIn() + expandVertically(),
                    exit = fadeOut() + shrinkVertically(),
                ) {
                    SectionCard(title = stringResource(R.string.access_details)) {
                        SelectionContainer { LtrText(text = details, maxLines = 40) }
                    }
                }
            }
        }
        item {
            AnimatedBanner(
                visible = ui.error != null,
                text = ui.error ?: "",
                error = true,
            )
        }
        /* Audio format: the reason a track used to play slow. */
        item {
            SectionCard(title = stringResource(R.string.studio_audio_title)) {
                AudioFormatBlock(
                    match = ui.audioMatch,
                    busy = ui.busy,
                    onPick = vm::setAudioTarget,
                )
            }
        }

        item {
            AnimatedBanner(
                visible = ui.message != null && ui.error == null,
                text = ui.message ?: "",
            )
        }

        /* Advanced: everything a tinkerer needs, folded away by default. */
        item {
            SecondaryButton(
                text = if (advancedOpen) "\u2212 " + stringResource(R.string.advanced_details)
                else "+ " + stringResource(R.string.advanced_details),
                onClick = { advancedOpen = !advancedOpen },
                modifier = Modifier.fillMaxWidth(),
            )
        }
        item {
            AnimatedVisibility(
                visible = advancedOpen,
                enter = fadeIn() + expandVertically(),
                exit = fadeOut() + shrinkVertically(),
            ) {
                SectionCard(
                    title = stringResource(R.string.advanced_details),
                    modifier = Modifier.animateContentSize(),
                ) {
                    ui.diff?.let { diff ->
                        if (diff.changed) {
                            Text(
                                text = if (diff.baseline) {
                                    stringResource(R.string.studio_changes_baseline, diff.tracks.size)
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
                        }
                    }
                    PrimaryButton(
                        text = stringResource(R.string.advanced_pack),
                        onClick = vm::pack,
                        modifier = Modifier.fillMaxWidth(),
                        enabled = ui.tracks.isNotEmpty() && !ui.busy,
                    )
                    Text(
                        text = stringResource(R.string.advanced_pack_hint),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    ui.outputPath?.let { output ->
                        KeyValueRow(stringResource(R.string.studio_osw), output)
                        ui.idxPath?.let { KeyValueRow(stringResource(R.string.studio_idx), it) }
                        SecondaryButton(
                            text = stringResource(R.string.studio_export),
                            onClick = { exportFolder.launchSafe(null, vm::pickerFailed) },
                            modifier = Modifier.fillMaxWidth(),
                            enabled = !ui.busy,
                        )
                    }
                    if (ui.warnings.isNotEmpty()) {
                        Text(
                            text = stringResource(R.string.studio_warnings),
                            style = MaterialTheme.typography.titleSmall,
                        )
                        ui.warnings.take(10).forEach { warning ->
                            LtrText(
                                text = warning,
                                style = MaterialTheme.typography.labelSmall,
                                color = MaterialTheme.colorScheme.onSurfaceVariant,
                                maxLines = 3,
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun SuccessCard(
    stationName: String,
    success: ApplySuccess,
    onOpenGame: () -> Unit,
    onRestore: () -> Unit,
    onDismiss: () -> Unit,
) {
    val installed = success.installed
    val clipboard = LocalClipboardManager.current
    val haptics = LocalHapticFeedback.current
    var copied by rememberSaveable { mutableStateOf(false) }
    SectionCard {
        Text(
            text = stringResource(R.string.success_title),
            style = MaterialTheme.typography.headlineSmall,
            color = MaterialTheme.colorScheme.primary,
        )
        Text(
            text = if (installed) {
                stringResource(R.string.success_body, stationName)
            } else {
                stringResource(R.string.success_pack_only)
            },
            style = MaterialTheme.typography.bodyMedium,
        )
        if (installed) {
            StatusPill(text = stringResource(R.string.apply_ok), positive = true)
            /* Proof, not just a badge: what landed, how big it is, and what
             * the slots play now. Copied verbatim into a bug report. */
            ProofLine(
                stringResource(
                    R.string.success_proof_slots,
                    ltr(success.replaced.toString()),
                    ltr(success.entries.toString()),
                ),
            )
            ProofLine(
                stringResource(R.string.success_proof_size, ltr(formatBytes(success.bytes))),
            )
            success.format?.let {
                ProofLine(stringResource(R.string.success_proof_format, ltr(it)))
            }
            success.path?.let {
                ProofLine(stringResource(R.string.success_proof_path, ltr(it)))
            }
            if (success.verified) {
                ProofLine(stringResource(R.string.success_proof_verified))
            }
            LinkButton(
                text = stringResource(
                    if (copied) R.string.success_report_copied else R.string.success_copy_report,
                ),
                onClick = {
                    clipboard.setText(AnnotatedString(success.report()))
                    copied = true
                    haptics.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                },
            )
        } else {
            StatusPill(
                text = stringResource(R.string.apply_pack_only_badge),
                positive = true,
                warning = true,
            )
        }
        PrimaryButton(
            text = stringResource(R.string.open_game),
            onClick = onOpenGame,
            modifier = Modifier.fillMaxWidth(),
        )
        SecondaryButton(
            text = stringResource(R.string.restore_radio),
            onClick = onRestore,
            modifier = Modifier.fillMaxWidth(),
        )
        SecondaryButton(
            text = stringResource(R.string.common_dismiss),
            onClick = onDismiss,
            modifier = Modifier.fillMaxWidth(),
        )
    }
}

/** One line of the install receipt; monospace so numbers line up. */
@Composable
private fun ProofLine(text: String) {
    /* Monospace for the values, but the direction must follow the sentence:
     * an Arabic label with an LTR-only value would put the path first. */
    Text(
        text = text,
        style = MaterialTheme.typography.bodySmall.copy(textDirection = TextDirection.Content),
        fontFamily = FontFamily.Monospace,
        color = MaterialTheme.colorScheme.onSurfaceVariant,
    )
}

/** The receipt as plain text, for pasting into a bug report. */
private fun ApplySuccess.report(): String = buildString {
    appendLine("GTTDroid station install")
    appendLine("station=$stationCode")
    appendLine("replaced=$replaced of $entries")
    appendLine("bytes=$bytes")
    format?.let { appendLine("format=$it") }
    path?.let { appendLine("path=$it") }
    appendLine("verified=$verified")
}

@Composable
private fun stageLabel(stage: RadioInstaller.Stage?, converting: Boolean = false): String? =
    when (stage) {
        RadioInstaller.Stage.EXTRACTING -> stringResource(R.string.stage_extracting)
        RadioInstaller.Stage.CLEANING -> if (converting) {
            stringResource(R.string.stage_converting)
        } else {
            stringResource(R.string.stage_cleaning)
        }
        RadioInstaller.Stage.INSTALLING -> stringResource(R.string.stage_installing)
        null -> null
    }

/**
 * "44.1 kHz Stereo to 32 kHz Mono, converted automatically", plus the manual
 * override for a station whose slots cannot be read.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun AudioFormatBlock(
    match: AudioMatch,
    busy: Boolean,
    onPick: (AudioTarget) -> Unit,
) {
    var open by rememberSaveable { mutableStateOf(false) }
    val source = match.source
    val target = match.targetFormat
    Text(
        text = if (source == null) {
            stringResource(R.string.audio_unknown)
        } else {
            stringResource(R.string.audio_match_line, source.label, target.label)
        },
        style = MaterialTheme.typography.bodyMedium,
        color = MaterialTheme.colorScheme.onSurface
    )
    Text(
        text = when {
            match.guessed -> stringResource(R.string.audio_guessed, target.label)
            match.needsConversion -> stringResource(R.string.audio_convert_note)
            else -> stringResource(R.string.audio_ok_note)
        },
        style = MaterialTheme.typography.labelSmall,
        color = if (match.guessed) {
            MaterialTheme.colorScheme.error
        } else {
            MaterialTheme.colorScheme.onSurfaceVariant
        }
    )
    match.station?.takeIf { it.found }?.let { station ->
        Text(
            text = stringResource(
                R.string.audio_station_slots,
                station.slotsAgreeing,
                station.slotsParsed,
            ),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant
        )
    }
    LinkButton(
        text = if (open) "\u2212 " + stringResource(R.string.audio_change)
        else "+ " + stringResource(R.string.audio_change),
        onClick = { open = !open }
    )
    if (open) {
        FlowRow(
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            AudioTarget.CHOICES.forEach { choice ->
                FilterChip(
                    selected = choice == match.target,
                    onClick = { onPick(choice) },
                    enabled = !busy,
                    label = {
                        Text(
                            when (choice) {
                                is AudioTarget.Auto -> stringResource(R.string.audio_target_auto)
                                is AudioTarget.Fixed -> formatLabel(choice.format)
                            }
                        )
                    },
                )
            }
        }
    }
}

@Composable
private fun formatLabel(format: AudioFormat): String = stringResource(
    if (format.channels > 1) R.string.audio_format_stereo else R.string.audio_format_mono,
    AudioFormat.rateLabel(format.sampleRateHz),
)

@Composable
private fun pathStatusText(status: PathStatus, audioFiles: Int): String = when (status) {
    PathStatus.EMPTY -> stringResource(R.string.path_empty)
    PathStatus.NOT_FOUND -> stringResource(R.string.path_not_found)
    PathStatus.NOT_DIRECTORY -> stringResource(R.string.path_not_directory)
    PathStatus.UNREADABLE -> stringResource(R.string.path_unreadable)
    PathStatus.NO_AUDIO -> stringResource(R.string.path_no_audio)
    PathStatus.OK -> pluralStringResource(R.plurals.files_count, audioFiles, audioFiles)
}

@Composable
private fun TrackItem(
    row: TrackRow,
    selected: Boolean,
    enabled: Boolean,
    onToggle: () -> Unit,
) {
    SectionCard {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Checkbox(
                checked = selected,
                onCheckedChange = { onToggle() },
                enabled = enabled,
            )
            LtrText(
                text = row.info.name,
                style = MaterialTheme.typography.titleMedium,
                maxLines = 1,
                modifier = Modifier.weight(1f),
            )
        }
        Row(
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            LtrText(
                text = formatBytes(row.info.size),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                maxLines = 1,
            )
            when (row.state) {
                TrackState.READY -> StatusPill(
                    text = stringResource(R.string.track_ready),
                    positive = true,
                )
                TrackState.AUTO_CLEANED -> StatusPill(
                    text = stringResource(R.string.track_cleaned),
                    positive = true,
                )
                TrackState.UNREADABLE -> StatusPill(
                    text = unreadableLabel(row),
                    positive = false,
                )
            }
        }
    }
}

/**
 * Why this track cannot be installed, in the words the user needs: the
 * container it really is, or that its payload holds no frame at all.
 */
@Composable
private fun unreadableLabel(row: TrackRow): String {
    return when (row.probe?.problem(row.info.name)) {
        AudioIssue.NO_FRAME -> stringResource(R.string.track_no_frames)
        AudioIssue.NOT_AUDIO -> {
            val container = row.probe?.kindName?.takeIf { it.isNotBlank() }
            if (container == null) {
                stringResource(R.string.track_unreadable)
            } else {
                stringResource(R.string.track_not_mp3, container)
            }
        }
        else -> stringResource(R.string.track_unreadable)
    }
}

/**
 * Launch GTA: SA when it is installed; never crash when it is not. A null
 * intent is not proof of a missing game (Android 11+ hides packages the
 * manifest does not name), so the toast adds GameApk's reason when a lookup
 * has already run.
 */
private fun openGame(context: Context) {
    val intent: Intent? = context.packageManager.getLaunchIntentForPackage(GamePaths.PACKAGE)
    if (intent == null) {
        val why = GameApk.refusal?.let { "\n$it" }.orEmpty()
        Toast.makeText(context, context.getString(R.string.open_game_missing) + why, Toast.LENGTH_LONG)
            .show()
        return
    }
    intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
    runCatching { context.startActivity(intent) }.onFailure {
        Toast.makeText(context, context.getString(R.string.open_game_missing), Toast.LENGTH_LONG).show()
    }
}

