/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.ui

import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.navigation.NavGraph.Companion.findStartDestination
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import com.m5dev.gttdroid.R
import com.m5dev.gttdroid.data.AppError
import com.m5dev.gttdroid.data.CrashReports
import com.m5dev.gttdroid.data.ErrorCenter
import com.m5dev.gttdroid.data.ShizukuSupport
import com.m5dev.gttdroid.ui.components.ErrorDialog
import com.m5dev.gttdroid.ui.screens.AboutScreen
import com.m5dev.gttdroid.ui.screens.CustomRadioScreen
import com.m5dev.gttdroid.ui.screens.HomeScreen
import com.m5dev.gttdroid.ui.screens.ObbScreen
import com.m5dev.gttdroid.ui.screens.RadioStudioScreen

private data class Destination(
    val route: String,
    val label: Int,
    val icon: ImageVector,
)

private val destinations = listOf(
    Destination("home", R.string.nav_home, Icons.Default.Home),
    Destination("studio", R.string.nav_studio, Icons.Default.PlayArrow),
    Destination("custom", R.string.nav_custom, Icons.Default.Settings),
    Destination("obb", R.string.nav_obb, Icons.Default.Build),
    Destination("about", R.string.nav_about, Icons.Default.Info),
)

@Composable
fun GttApp() {
    val navController = rememberNavController()
    val backStack by navController.currentBackStackEntryAsState()
    val currentRoute = backStack?.destination?.route
    val context = LocalContext.current

    /* One dialog for every unexpected error, plus the report of a crash that
     * killed the previous session. */
    var error by remember { mutableStateOf<AppError?>(null) }
    val crashTitle = stringResource(R.string.error_last_crash)
    val crashBody = stringResource(R.string.error_last_crash_body)

    DisposableEffect(Unit) {
        val listener: (AppError) -> Unit = { error = it }
        ErrorCenter.addListener(listener)
        onDispose { ErrorCenter.removeListener(listener) }
    }

    LaunchedEffect(Unit) {
        val report = CrashReports.read(context)
        if (report != null) {
            CrashReports.clear(context)
            error = AppError(crashTitle, crashBody, report)
        }
    }

    Scaffold(
        bottomBar = {
            NavigationBar(
                Modifier.heightIn(min = 80.dp),
                containerColor = MaterialTheme.colorScheme.surfaceContainer,
            ) {
                destinations.forEach { destination ->
                    NavigationBarItem(
                        selected = currentRoute == destination.route,
                        onClick = {
                            navController.navigate(destination.route) {
                                popUpTo(navController.graph.findStartDestination().id) {
                                    saveState = true
                                }
                                launchSingleTop = true
                                restoreState = true
                            }
                        },
                        icon = {
                            Icon(
                                imageVector = destination.icon,
                                contentDescription = stringResource(destination.label),
                                modifier = Modifier.size(22.dp),
                            )
                        },
                        label = {
                            /* Two lines, no letter spacing (Arabic letters
                             * must not be pushed apart), and a 15 sp line box
                             * so Arabic descenders are never clipped on a
                             * 360 dp screen. */
                            Text(
                                text = stringResource(destination.label),
                                style = MaterialTheme.typography.labelSmall,
                                textAlign = TextAlign.Center,
                                lineHeight = 15.sp,
                                letterSpacing = 0.sp,
                                maxLines = 2,
                                softWrap = true,
                                overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.fillMaxWidth(),
                            )
                        },
                        alwaysShowLabel = true,
                        colors = NavigationBarItemDefaults.colors(
                            selectedIconColor = MaterialTheme.colorScheme.primary,
                            selectedTextColor = MaterialTheme.colorScheme.primary,
                            indicatorColor = MaterialTheme.colorScheme.primary.copy(alpha = 0.16f),
                            unselectedIconColor = MaterialTheme.colorScheme.onSurfaceVariant,
                            unselectedTextColor = MaterialTheme.colorScheme.onSurfaceVariant,
                        ),
                    )
                }
            }
        },
    ) { padding ->
        NavHost(
            navController = navController,
            startDestination = "home",
            modifier = Modifier.padding(padding),
        ) {
            composable("home") {
                HomeScreen(
                    onOpenStudio = { navController.navigate("studio") },
                    onOpenCustom = { navController.navigate("custom") },
                    onOpenObb = { navController.navigate("obb") },
                )
            }
            composable("studio") { RadioStudioScreen() }
            composable("custom") {
                CustomRadioScreen(onUseStudio = { navController.navigate("studio") })
            }
            composable("obb") { ObbScreen() }
            composable("about") {
                AboutScreen(onOpenUrl = { url -> ShizukuSupport.openUrl(context, url) })
            }
        }
    }

    error?.let { current ->
        ErrorDialog(error = current, onDismiss = { error = null })
    }
}
