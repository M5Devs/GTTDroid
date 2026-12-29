/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package dev.gttdroid.app.ui

import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Build
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Info
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.Icon
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.navigation.NavGraph.Companion.findStartDestination
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import dev.gttdroid.app.R
import dev.gttdroid.app.data.ShizukuSupport
import dev.gttdroid.app.ui.screens.AboutScreen
import dev.gttdroid.app.ui.screens.CustomRadioScreen
import dev.gttdroid.app.ui.screens.HomeScreen
import dev.gttdroid.app.ui.screens.ObbScreen
import dev.gttdroid.app.ui.screens.RadioStudioScreen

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

    Scaffold(
        bottomBar = {
            NavigationBar {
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
                            )
                        },
                        label = { Text(stringResource(destination.label)) },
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
            composable("custom") { CustomRadioScreen() }
            composable("obb") { ObbScreen() }
            composable("about") {
                AboutScreen(onOpenUrl = { url -> ShizukuSupport.openUrl(context, url) })
            }
        }
    }
}
