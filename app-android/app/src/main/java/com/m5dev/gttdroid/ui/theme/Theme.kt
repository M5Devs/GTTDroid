/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui.theme

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Shapes
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

private val DarkColors = darkColorScheme(
    primary = Color(0xFFFFB74D),
    onPrimary = Color(0xFF3B2500),
    primaryContainer = Color(0xFF573800),
    onPrimaryContainer = Color(0xFFFFDDB3),
    secondary = Color(0xFF7FD1C1),
    onSecondary = Color(0xFF00382F),
    tertiary = Color(0xFFA9B4E8),
    onTertiary = Color(0xFF1A2450),
    background = Color(0xFF0E1116),
    onBackground = Color(0xFFE6E8EC),
    surface = Color(0xFF161B22),
    onSurface = Color(0xFFE6E8EC),
    surfaceVariant = Color(0xFF202733),
    onSurfaceVariant = Color(0xFFBFC6D1),
    outline = Color(0xFF4A5361),
    outlineVariant = Color(0xFF2A3240),
    error = Color(0xFFFF8A80),
    onError = Color(0xFF4A0000),
    /* A flat charcoal ladder: cards sit one step above the background, the
     * navigation bar one step above the cards. No shadows, no tinting. */
    surfaceContainerLowest = Color(0xFF0B0E13),
    surfaceContainerLow = Color(0xFF161B22),
    surfaceContainer = Color(0xFF1A202A),
    surfaceContainerHigh = Color(0xFF212934),
    surfaceContainerHighest = Color(0xFF28313E),
    surfaceTint = Color(0xFFFFB74D),
)

private val LightColors = lightColorScheme(
    primary = Color(0xFF9A5B00),
    onPrimary = Color(0xFFFFFFFF),
    primaryContainer = Color(0xFFFFDDB3),
    onPrimaryContainer = Color(0xFF301F00),
    secondary = Color(0xFF1F6F63),
    onSecondary = Color(0xFFFFFFFF),
    tertiary = Color(0xFF47558A),
    onTertiary = Color(0xFFFFFFFF),
    background = Color(0xFFF7F7FA),
    onBackground = Color(0xFF1A1C1F),
    surface = Color(0xFFFFFFFF),
    onSurface = Color(0xFF1A1C1F),
    surfaceVariant = Color(0xFFE8EAEF),
    onSurfaceVariant = Color(0xFF454B54),
    outline = Color(0xFF8A929C),
    outlineVariant = Color(0xFFD6DAE1),
    error = Color(0xFFB3261E),
    onError = Color(0xFFFFFFFF),
    surfaceContainerLowest = Color(0xFFFFFFFF),
    surfaceContainerLow = Color(0xFFFFFFFF),
    surfaceContainer = Color(0xFFF1F2F6),
    surfaceContainerHigh = Color(0xFFE9EBF1),
    surfaceContainerHighest = Color(0xFFE2E5EC),
    surfaceTint = Color(0xFF9A5B00),
)

/**
 * One radius scale for the whole app: chips and pills are 12, cards 16,
 * sheets and the hero card 20. Mixing radii is what made the screens look
 * assembled from parts.
 */
private val GttShapes = Shapes(
    extraSmall = RoundedCornerShape(8.dp),
    small = RoundedCornerShape(12.dp),
    medium = RoundedCornerShape(16.dp),
    large = RoundedCornerShape(20.dp),
    extraLarge = RoundedCornerShape(28.dp),
)

private val GttTypography = Typography(
    headlineLarge = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.Bold,
        fontSize = 30.sp,
        letterSpacing = (-0.5).sp,
    ),
    headlineSmall = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.SemiBold,
        fontSize = 21.sp,
    ),
    titleMedium = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.SemiBold,
        fontSize = 16.sp,
    ),
    bodyMedium = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.Normal,
        fontSize = 14.sp,
        lineHeight = 20.sp,
    ),
    titleSmall = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.SemiBold,
        fontSize = 14.sp,
    ),
    bodySmall = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.Normal,
        fontSize = 12.sp,
        lineHeight = 16.sp,
    ),
    labelSmall = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.Medium,
        fontSize = 11.sp,
        letterSpacing = 0.6.sp,
    ),
    labelLarge = TextStyle(
        fontFamily = FontFamily.SansSerif,
        fontWeight = FontWeight.SemiBold,
        fontSize = 14.sp,
        letterSpacing = 0.1.sp,
    ),
)

@Composable
fun GttTheme(
    darkTheme: Boolean = isSystemInDarkTheme(),
    content: @Composable () -> Unit,
) {
    MaterialTheme(
        colorScheme = if (darkTheme) DarkColors else LightColors,
        typography = GttTypography,
        shapes = GttShapes,
        content = content,
    )
}
