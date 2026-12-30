/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.domain

import androidx.annotation.StringRes
import com.m5dev.gttdroid.R

/**
 * One vanilla GTA: SA radio station that can carry custom music. The code is
 * the file name stem of `<code>.osw` inside `files/audio/STREAMS`.
 */
data class GtaStation(
    val code: String,
    @StringRes val nameRes: Int,
    val recommended: Boolean = false,
)

/**
 * Vanilla station codes shipped by SA 2.00. `AA` is the police radio and is
 * intentionally absent: overwriting it breaks the wanted-level dispatch.
 */
val GTA_STATIONS: List<GtaStation> = listOf(
    GtaStation("MH", R.string.station_mh, recommended = true),
    GtaStation("CH", R.string.station_ch),
    GtaStation("CO", R.string.station_co),
    GtaStation("CR", R.string.station_cr),
    GtaStation("DS", R.string.station_ds),
    GtaStation("HC", R.string.station_hc),
    GtaStation("MR", R.string.station_mr),
    GtaStation("NJ", R.string.station_nj),
    GtaStation("RE", R.string.station_re),
    GtaStation("RG", R.string.station_rg),
    GtaStation("TK", R.string.station_tk),
)

const val DEFAULT_STATION_CODE = "MH"

fun stationByCode(code: String): GtaStation? = GTA_STATIONS.firstOrNull { it.code == code }

fun stationOrDefault(code: String): GtaStation =
    stationByCode(code) ?: stationByCode(DEFAULT_STATION_CODE)!!
