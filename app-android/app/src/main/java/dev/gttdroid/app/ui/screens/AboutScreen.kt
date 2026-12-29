/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package dev.gttdroid.app.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import dev.gttdroid.app.BuildConfig
import dev.gttdroid.app.R
import dev.gttdroid.app.ui.components.Banner
import dev.gttdroid.app.ui.components.KeyValueRow
import dev.gttdroid.app.ui.components.LinkButton
import dev.gttdroid.app.ui.components.SectionCard

@Composable
fun AboutScreen(onOpenUrl: (String) -> Unit) {
    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        item {
            Text(
                text = stringResource(R.string.about_title),
                style = MaterialTheme.typography.headlineSmall,
            )
        }
        item {
            SectionCard(title = stringResource(R.string.about_build)) {
                KeyValueRow(stringResource(R.string.about_version), BuildConfig.VERSION_NAME)
                KeyValueRow(
                    stringResource(R.string.about_engine),
                    dev.gttdroid.app.native.GttNative.version(),
                )
                KeyValueRow(stringResource(R.string.about_license), "GPL-3.0-or-later")
            }
        }
        item {
            SectionCard(title = stringResource(R.string.about_license_title)) {
                Text(
                    text = stringResource(R.string.about_license_body),
                    style = MaterialTheme.typography.bodyMedium,
                )
            }
        }
        item { Banner(stringResource(R.string.home_no_assets)) }
        item {
            SectionCard(title = stringResource(R.string.about_links)) {
                LinkButton(stringResource(R.string.about_source)) {
                    onOpenUrl("https://github.com/gttdroid/GTTDroid")
                }
                LinkButton(stringResource(R.string.about_coffee)) {
                    onOpenUrl("https://www.buymeacoffee.com/gttdroid")
                }
                LinkButton(stringResource(R.string.about_shizuku)) {
                    onOpenUrl("https://shizuku.rikka.app/")
                }
                LinkButton(stringResource(R.string.about_aml)) {
                    onOpenUrl("https://github.com/RusJJ/AndroidModLoader")
                }
            }
        }
    }
}
