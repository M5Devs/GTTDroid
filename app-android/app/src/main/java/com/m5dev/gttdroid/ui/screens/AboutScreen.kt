/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.intl.Locale
import androidx.compose.ui.unit.dp
import com.m5dev.gttdroid.BuildConfig
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.domain.ltr
import com.m5dev.gttdroid.ui.components.Banner
import com.m5dev.gttdroid.ui.components.GttMark
import com.m5dev.gttdroid.ui.components.KeyValueRow
import com.m5dev.gttdroid.ui.components.LinkButton
import com.m5dev.gttdroid.ui.components.SectionCard
import com.m5dev.gttdroid.ui.components.StatusPill

@Composable
fun AboutScreen(onOpenUrl: (String) -> Unit) {
    LazyColumn(
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        /* The hero: the wordmark at its own aspect, the tagline, and the two
         * facts a user checks first (version, license). */
        item {
            Card(
                modifier = Modifier.fillMaxWidth(),
                colors = CardDefaults.cardColors(
                    containerColor = MaterialTheme.colorScheme.surfaceContainerLow,
                ),
            ) {
                Column(
                    Modifier.fillMaxWidth().padding(20.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    GttMark(height = 34)
                    Text(
                        text = stringResource(R.string.home_subtitle),
                        style = MaterialTheme.typography.titleMedium,
                    )
                    Text(
                        text = stringResource(R.string.about_hero_body),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        StatusPill(
                            text = ltr("v" + BuildConfig.VERSION_NAME),
                            positive = true,
                        )
                        StatusPill(text = ltr("GPL-3.0-or-later"), positive = true)
                    }
                }
            }
        }
        item {
            SectionCard(title = stringResource(R.string.about_build)) {
                KeyValueRow(stringResource(R.string.about_version), ltr(BuildConfig.VERSION_NAME))
                KeyValueRow(
                    stringResource(R.string.about_engine),
                    com.m5dev.gttdroid.native.GttNative.version(),
                )
                KeyValueRow(stringResource(R.string.about_license), ltr("GPL-3.0-or-later"))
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
                    onOpenUrl("https://github.com/M5Devs/GTTDroid")
                }
                LinkButton(stringResource(R.string.about_docs)) {
                    /* Arabic readers land on the Arabic guide, everyone else on
                     * the repository front page. */
                    onOpenUrl(
                        if (Locale.current.language == "ar") {
                            "https://github.com/M5Devs/GTTDroid/blob/main/README.ar.md"
                        } else {
                            "https://github.com/M5Devs/GTTDroid#readme"
                        },
                    )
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
