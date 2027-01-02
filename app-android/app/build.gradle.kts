plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

/*
 * Release signing comes from the environment so the keys never live in the
 * repository: ANDROID_KEYSTORE_* in CI (see .github/workflows/release.yml) is
 * decoded to a file and exported as GTT_KEYSTORE_FILE plus the three
 * GTT_* secrets. Without all four values the release build stays unsigned,
 * which is what a plain `assembleRelease` on a laptop should produce.
 */
val releaseKeystore = System.getenv("GTT_KEYSTORE_FILE")
val releaseKeyAlias = System.getenv("GTT_KEY_ALIAS")
val releaseStorePassword = System.getenv("GTT_KEYSTORE_PASSWORD")
val releaseKeyPassword = System.getenv("GTT_KEY_PASSWORD")
val hasReleaseKey = !releaseKeystore.isNullOrBlank() &&
    !releaseKeyAlias.isNullOrBlank() &&
    !releaseStorePassword.isNullOrBlank() &&
    !releaseKeyPassword.isNullOrBlank()

android {
    namespace = "com.m5dev.gttdroid"
    compileSdk = 35
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "com.m5dev.gttdroid"
        /* Android 5.0. Shizuku's client AARs declare 23/24, so the manifest
         * overrides their floor with tools:overrideLibrary; nothing from them
         * is loaded below API 29 (see data/ShizukuBridge.kt). */
        minSdk = 21
        targetSdk = 35
        /* major * 10000 + minor * 100 + patch -> 1.0.0 = 10000. 1.1.0 is an
         * experimental build (Shizuku binder delivery + the Arabic storage
         * line), so it takes the next code, 10001, rather than 10100. */
        versionCode = 10001
        versionName = "1.1.0"

        ndk {
            abiFilters += listOf("armeabi-v7a", "arm64-v8a")
        }
        externalNativeBuild {
            cmake {
                cppFlags += listOf("-std=c++17", "-fexceptions", "-frtti")
                arguments += listOf("-DANDROID_STL=c++_static")
            }
        }
    }

    signingConfigs {
        if (hasReleaseKey) {
            create("release") {
                storeFile = file(releaseKeystore!!)
                storePassword = releaseStorePassword
                keyAlias = releaseKeyAlias
                keyPassword = releaseKeyPassword
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro",
            )
            if (hasReleaseKey) {
                signingConfig = signingConfigs.getByName("release")
            }
        }
        debug {
            isMinifyEnabled = false
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    packaging {
        resources {
            excludes += "/META-INF/{AL2.0,LGPL2.1}"
        }
    }

    testOptions {
        unitTests.isReturnDefaultValues = true
    }
}

dependencies {
    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation(platform("androidx.compose:compose-bom:2024.12.01"))
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.ui:ui-tooling-preview")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-core")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.8.7")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.8.7")
    implementation("androidx.navigation:navigation-compose:2.8.5")
    implementation("androidx.documentfile:documentfile:1.0.1")

    // Official Shizuku client API only (no Shizuku app code is bundled).
    implementation("dev.rikka.shizuku:api:13.1.5")
    implementation("dev.rikka.shizuku:provider:13.1.5")

    debugImplementation("androidx.compose.ui:ui-tooling")

    testImplementation("junit:junit:4.13.2")
    testImplementation("org.jetbrains.kotlinx:kotlinx-coroutines-test:1.8.1")
}
