# Releasing GTTDroid

A release is a tag. Pushing `v*` runs
[`.github/workflows/release.yml`](../.github/workflows/release.yml), which builds
the APK and the AML radio plugin, verifies both, writes `SHA256SUMS.txt` and
publishes the GitHub Release with the notes from `CHANGELOG.md`.

## 1. Before tagging

```sh
# native: library, CLI, tests (Release with -Werror) and the plugin
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release -DGTT_WARNINGS_AS_ERRORS=ON
cmake --build build -j && ctest --test-dir build --output-on-failure
cmake -S gtt-radio-plugin -B build-plugin -DCMAKE_BUILD_TYPE=Release
cmake --build build-plugin -j && ctest --test-dir build-plugin --output-on-failure

# app: unit tests, lint (must report zero NewApi errors), debug APK
cd app-android && ./gradlew testDebugUnitTest lintDebug assembleDebug

# the release APK must also survive R8 shrinking
./gradlew assembleRelease   # unsigned unless a keystore is configured
```

Then:

1. Set `versionName` in [`app-android/app/build.gradle.kts`](../app-android/app/build.gradle.kts)
   and bump `versionCode` (`major * 10000 + minor * 100 + patch`).
2. Add the release section to [`CHANGELOG.md`](../CHANGELOG.md) **and** a
   `<!-- release:vX.Y.Z:start -->` … `<!-- release:vX.Y.Z:end -->` block with the
   English + Arabic notes the release page should show.
3. Commit on `main`, wait for `ci` to pass, then tag.

## 2. Create a release keystore (once)

Keep this file out of the repository and back it up: losing it means you cannot
update the app in place.

```sh
keytool -genkeypair -v \
  -keystore gttdroid.jks \
  -alias gttdroid \
  -keyalg RSA -keysize 4096 -validity 10000 \
  -storetype PKCS12
```

`keytool` asks for the store password, the key password (press Enter to reuse
the first) and your name/organisation fields. They end up in the certificate and
are visible in `apksigner verify --print-certs`, so keep them factual.

Check what you made:

```sh
keytool -list -v -keystore gttdroid.jks | head -20
```

## 3. Add the four GitHub secrets

Repository → **Settings → Secrets and variables → Actions → New repository
secret**. All four are required together; if any is missing the workflow builds
the clearly named `-universal-debug-signed.apk` fallback instead and says so in
the job summary and the release notes.

| Secret | Value |
|---|---|
| `ANDROID_KEYSTORE_BASE64` | `base64 -w0 gttdroid.jks` (one long line, no newlines) |
| `ANDROID_KEY_ALIAS` | the `-alias` you used, e.g. `gttdroid` |
| `ANDROID_KEYSTORE_PASSWORD` | the store password |
| `ANDROID_KEY_PASSWORD` | the key password |

The workflow decodes the keystore into `$RUNNER_TEMP/release.keystore` and
exports `GTT_KEYSTORE_FILE`, `GTT_KEY_ALIAS`, `GTT_KEYSTORE_PASSWORD` and
`GTT_KEY_PASSWORD`. `app/build.gradle.kts` reads exactly those variables and
only then attaches a `release` signing config, so nothing secret is ever in the
tree and a local `assembleRelease` stays unsigned.

Verify a local signed build without CI:

```sh
cd app-android
GTT_KEYSTORE_FILE=$PWD/../gttdroid.jks \
GTT_KEY_ALIAS=gttdroid \
GTT_KEYSTORE_PASSWORD=... GTT_KEY_PASSWORD=... \
  ./gradlew assembleRelease
"$ANDROID_HOME"/build-tools/*/apksigner verify --print-certs \
  app/build/outputs/apk/release/app-release.apk
```

## 4. Tag and publish

```sh
git tag -a v1.0.0 -m "GTTDroid 1.0.0"
git push origin v1.0.0
```

The release job then:

1. builds `gtt-radio-plugin` for `armeabi-v7a` and `arm64-v8a` and zips them as
   `GTTDroid-radio-plugin-aml-<tag>.zip`;
2. runs the unit tests and builds `assembleRelease` (or `assembleDebug` without
   a keystore);
3. asserts `minSdkVersion:'21'`, `versionName == <tag without v>`, both
   `lib/<abi>/libgttdroid.so` files and at least 17
   `Java_<applicationId>_native_GttNative_*` exports per ABI;
4. writes `SHA256SUMS.txt` over every asset;
5. publishes the Release with the bilingual notes.

`workflow_dispatch` runs the same job from the Actions tab with a `tag` input,
without creating a tag.

## 5. After the release

* Download the APK from the release page and check
  `apksigner verify --print-certs` shows *your* certificate, not the debug one.
* `aapt2 dump badging GTTDroid-vX.Y.Z.apk | head -3` should print
  `versionName='X.Y.Z'` and `sdkVersion:'21'`.
* Keep the keystore and its passwords safe; rotate only by shipping a new
  applicationId, because Android refuses in-place updates signed by a different
  key.
