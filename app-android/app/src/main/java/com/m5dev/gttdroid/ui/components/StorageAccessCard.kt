/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.components

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.AccessAction
import com.m5dev.gttdroid.data.AccessHeadline
import com.m5dev.gttdroid.data.ShizukuState
import com.m5dev.gttdroid.data.StorageMode
import com.m5dev.gttdroid.data.StorageReport

/**
 * One card for "can this app write into the game folder, and if not, what do I
 * tap". The same composable is used by the Home dashboard and Radio Studio so
 * both always agree, and the button always runs the action that matches the
 * current OS state (runtime permission, app settings, Shizuku, or SAF picker).
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun StorageAccessCard(
    report: StorageReport?,
    mode: StorageMode?,
    onGrant: (AccessAction) -> Unit,
    onOpenSettings: () -> Unit,
    onPickTree: () -> Unit,
    onChooseMode: (StorageMode) -> Unit,
    modifier: Modifier = Modifier,
) {
    SectionCard(
        title = stringResource(R.string.access_title),
        modifier = modifier,
        /* Amber only when nothing can write. Shizuku READY is a green state,
         * not a warning: on Android 11+ direct access is never available. */
        highlight = report != null && !report.headline.ready,
    ) {
        if (report == null) {
            Text(
                text = stringResource(R.string.access_checking),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            return@SectionCard
        }
        val action = report.action()
        val ready = report.headline.ready
        StatusPill(
            text = when (report.headline) {
                AccessHeadline.READY_DIRECT -> stringResource(R.string.access_ready)
                AccessHeadline.READY_SHIZUKU -> stringResource(R.string.access_ready_shizuku)
                AccessHeadline.NEED_PERMISSION ->
                    stringResource(R.string.access_need_permission)
                AccessHeadline.BLOCKED -> stringResource(R.string.access_blocked)
            },
            positive = ready,
            warning = report.headline == AccessHeadline.NEED_PERMISSION,
        )
        KeyValueRow(stringResource(R.string.access_target), report.targetDir)
        KeyValueRow(
            stringResource(R.string.access_os),
            stringResource(
                if (report.legacy) R.string.access_os_legacy else R.string.access_os_scoped,
                report.sdkInt,
            ),
        )
        KeyValueRow(
            stringResource(R.string.access_write),
            when {
                report.write.ok -> stringResource(R.string.access_write_ok)
                report.viaShizuku -> stringResource(R.string.access_write_shizuku)
                else -> report.write.describe()
            },
        )
        KeyValueRow(
            stringResource(R.string.access_mode),
            modeLabel(mode ?: report.preferred),
        )
        if (!ready) {
            Text(
                text = stringResource(
                    if (report.needsRuntimePermission) {
                        R.string.access_explain_permission
                    } else {
                        R.string.access_explain_blocked
                    },
                    report.sdkInt,
                ),
                style = MaterialTheme.typography.bodyMedium,
            )
            if (action != AccessAction.NONE) {
                PrimaryButton(
                    text = stringResource(R.string.access_grant),
                    onClick = { onGrant(action) },
                    modifier = Modifier.fillMaxWidth(),
                )
            }
            if (action != AccessAction.SAF_TREE) {
                SecondaryButton(
                    text = stringResource(R.string.access_pick_tree),
                    onClick = onPickTree,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
            if (report.permanentlyDenied) {
                SecondaryButton(
                    text = stringResource(R.string.access_app_info),
                    onClick = onOpenSettings,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }
        val options = modeOptions(report)
        if (options.size > 1) {
            Text(
                text = stringResource(R.string.access_mode_hint),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                options.forEach { option ->
                    FilterChip(
                        selected = (mode ?: report.preferred) == option,
                        onClick = { onChooseMode(option) },
                        label = { Text(modeLabel(option)) },
                    )
                }
            }
        }
        if (report.shizuku == ShizukuState.NOT_NEEDED && !report.write.ok) {
            Text(
                text = stringResource(R.string.access_saf_fallback),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        if (!ready && report.shizuku == ShizukuState.READY && !report.shizukuShell) {
            Text(
                text = stringResource(R.string.access_shizuku_no_shell),
                style = MaterialTheme.typography.labelSmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
            report.preferred?.let { preferred ->
                if (!ready) {
                    Text(
                        text = stringResource(
                            R.string.access_preferred,
                            modeLabel(preferred),
                        ),
                        style = MaterialTheme.typography.labelSmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }
        }
        /* Kept for screen readers and for bug reports: one line per fact. */
        LtrText(
            text = report.details(),
            style = MaterialTheme.typography.labelSmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            maxLines = 8,
        )
    }
}

/** Every path that could work right now; the picker is hidden when empty. */
fun modeOptions(report: StorageReport): List<StorageMode> = buildList {
    if (report.write.ok) add(StorageMode.DIRECT)
    if (report.shizuku == ShizukuState.READY && report.shizukuShell) add(StorageMode.SHIZUKU)
    if (report.safTree) add(StorageMode.SAF)
}

@Composable
fun modeLabel(mode: StorageMode?): String = when (mode) {
    StorageMode.DIRECT -> stringResource(R.string.access_mode_direct)
    StorageMode.SHIZUKU -> stringResource(R.string.access_mode_shizuku)
    StorageMode.SAF -> stringResource(R.string.access_mode_saf)
    null -> stringResource(R.string.access_mode_none)
}
