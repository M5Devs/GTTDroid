/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.components

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.AppError
import androidx.compose.ui.res.stringResource

/** Copyable details for an unexpected error; never shown for routine messages. */
@Composable
fun ErrorDialog(error: AppError, onDismiss: () -> Unit) {
    val context = LocalContext.current
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(error.title) },
        text = {
            Column(
                Modifier
                    .heightIn(max = 320.dp)
                    .verticalScroll(rememberScrollState()),
            ) {
                Text(text = error.message, style = MaterialTheme.typography.bodyMedium)
                if (!error.details.isNullOrBlank()) {
                    SelectionContainer {
                        LtrText(
                            text = error.details,
                            style = MaterialTheme.typography.labelSmall,
                            maxLines = 400,
                        )
                    }
                }
            }
        },
        confirmButton = {
            TextButton(
                onClick = {
                    copyToClipboard(context, error.asText())
                    onDismiss()
                },
            ) { Text(stringResource(R.string.common_copy)) }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text(stringResource(R.string.common_dismiss)) }
        },
    )
}

private fun copyToClipboard(context: Context, text: String) {
    val manager = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager ?: return
    manager.setPrimaryClip(ClipData.newPlainText("GTTDroid", text))
}
