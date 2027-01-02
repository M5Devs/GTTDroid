# Changelog

All notable changes to GTTDroid. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

The block between the `release:v1.0.0` markers below is what
`.github/workflows/release.yml` attaches to the GitHub Release, so it is written
for someone reading the release page, in English and Arabic.

## [1.1.0] - unreleased

Not tagged yet: this is the experimental build pushed to CI for the Oppo A73
(Android 12) and Oppo A15 (Android 10) test pass.

### Added

* **AIO installs work.** GTA: SA `2.11.277` (2.46 GB) ships without
  `main.*.obb`; its station archives live in `base.apk`. `RadioInstaller` now
  tries the OBB, then the installed APK (`sourceDir` plus every
  `splitSourceDirs`), then `files/audio/STREAMS`, all through the same
  byte-range window. Nothing is extracted and the 2.46 GB APK is never copied.
  A DEFLATE asset inside the APK is reported as `DEFLATE, only STORE entries
  can be streamed` instead of "the game has not unpacked its audio", and a
  failed lookup lists every path tried, its readability, the entry count and
  the `.osw` names each archive holds.
* **Home recognises an AIO install**: `AIO APK (2.46 GB) — no OBB needed`, with
  the OBB row reading `not needed (AIO APK)` instead of "missing".
* **Restore original works for AIO too**: the revert marker gained an `apk`
  origin, so the vanilla station is re-extracted from the APK and no 60 MB copy
  is parked on the phone.

### Changed

* **Storage Access is green when Shizuku is ready.** The card derives one
  headline — `READY_DIRECT`, `READY_SHIZUKU` ("Ready via Shizuku"),
  `NEED_PERMISSION`, `BLOCKED` — so the pill, the amber highlight and the
  explanation can no longer disagree with the action button. On Android 11+
  the always-`false` direct write no longer reads as "blocked" when a granted
  Shizuku shell can write; the mode chips stay available.
* **No more lag after Shizuku connects.** The shell probe result is cached and
  dropped only by an explicit **Refresh**, a binder event or a permission
  change, and a `RefreshDebouncer` turns a burst of resumes, binder events and
  permission results into one probe on `Dispatchers.IO`. A debug build logs a
  stack trace if a probe ever runs on the main thread.

### Fixed

* **Shizuku reported NOT_RUNNING while Shizuku was running.** The app never
  received the binder because `rikka.shizuku.ShizukuProvider` was missing from
  `AndroidManifest.xml`: `Shizuku.pingBinder()` stayed `false` no matter what
  the Shizuku app did. The provider is declared now, and the app also registers
  `addBinderReceivedListenerSticky`, `addBinderDeadListener` and
  `addRequestPermissionResultListener` (removed with the same instances when the
  screen goes away), so the card updates the moment the binder arrives or dies
  and after the permission dialog closes.
* **The Storage Access card printed `أندرويد d$1%`.** The label row rendered
  `access_os` (`Android %1$d`) without passing the API level, so the raw
  specifier reached the screen and read right-to-left as `d$1%`. The label is a
  plain word now and the version stays on the value line beneath it.
* Diagnostics now separate the three independent Shizuku checks
  (`installed`, `ping`, `permission`, `shell`, `uid`) instead of one
  `shizuku=NOT_RUNNING` line, and log each binder event under the
  `GTTDroid/Shizuku` logcat tag.

## [1.0.0] - 2026-12-29

<!-- release:v1.0.0:start -->

## GTTDroid 1.0.0 — a sample station in three taps

Radio Studio is out of beta. It replaces the music in a station the game already
has, on a stock Play Store install: no root, no AndroidModLoader, no modded APK.

**Verified on a real phone:** Oppo A15, Android 10 (API 29), 2–3 GB RAM, 32 GB
eMMC with ~1.4 GB free, GTA: SA 2.00 — chose a compilation, tapped Apply, opened
the game and the station played it in the car, cleanly.

### Radio Studio

* **Vanilla `.osw`, rebuilt in place.** DJ speech, jingles and station idents
  stay byte for byte; only the large music slots change.
* **Zero duplication.** Every slot that reuses a track points at the same bytes
  in the archive, so a 53 MB compilation costs ~53 MB instead of 16 × 53 MB.
* **Streamed, never extracted.** The station is read through a byte-range window
  straight from `main.*.obb`, from `files/audio/STREAMS`, or from the granted SAF
  tree, and written once into `<CODE>.osw.tmp` before an atomic rename.
  No staging copy in the cache, and no scratch file outlives the job.
* **Automatic tag strip.** ID3v2 (including Snaptube cover art) and ID3v1 are
  dropped while packing.
* **Slot-matched conversion.** `minimp3` decodes, a windowed-sinc resampler and
  `shine` encode at the rate and channel count the station's own slots use, so a
  44.1 kHz stereo download plays at the right speed and pitch instead of
  chipmunk-slow. Built `-O2` in every variant, including Debug.
* **Zero-copy revert.** *Restore original radio* re-extracts the original
  `<CODE>.osw` from the OBB, or restores the private backup, whichever is
  cheaper; a marker file says which.
* **`verifyInstalled()`.** After the write the placed archive is reopened and
  recomputed before the app reports success, so a truncated copy is an error,
  not a silent half-install.
* **Pick MP3 files.** Only the tracks you tick reach the station; unreadable
  picks are reported, not fatal.
* **Space is known before writing.** An exact estimate is shown first and Apply
  is disabled when it does not fit; a kernel `ENOSPC` becomes the same sentence
  with "Nothing was changed".

### Custom Radio (AML plugin)

* `gtt-radio-plugin`: an AML C++ station driven by `gtt_radio.ini`, hooking SA
  2.00 `CAudioEngine`, decoding with `minimp3` and playing through OpenSL ES.
* Manifest auto-rescan: added, removed and modified tracks appear as
  `+N / -M / ~K` and only touched files are repacked.
* Playback modes: `random`, `sequential` and `radio` (seeded start, then order
  and loop).
* **On-device AML testing is still pending** — the plugin builds for both ABIs
  and its host-side tests pass, but it has not been run against the live AML
  runtime on a phone yet. Radio Studio does not need it.

### Core and tooling

* `gtt-core`: surgical in-place STORE-ZIP/OBB patcher (`list`, `replace`,
  `compact`), `.osw` + `.osw.idx` reader/writer, audio conversion, streaming
  I/O with 64 KiB buffers — about **3.5 MB RSS** while patching an OBB.
* `gtt-cli` for every operation, so nothing needs the app to be tested.

### Localization and branding

* Full English and Arabic UI with RTL-correct numbers, paths and sizes.
* `GTT` wordmark and adaptive icon traced from **Chomsky** (SIL OFL 1.1);
  bitmap launcher icons for Android 5–7 launchers that ignore vectors.

### Platform

* **Android 5.0+ (API 21)** on `armeabi-v7a` and `arm64-v8a`.
* Android 11+ can optionally use **Shizuku** (the official external app) to
  write `Android/data`; below that the app asks once for the permission pair.
  Shizuku is never linked into a code path that runs under API 29.
* SAF folder grant as the no-root fallback everywhere.

### Licence

GPL-3.0-or-later. No ads, no telemetry, and **no game assets** — the repository
contains source code, documentation and synthetic test data only.

---

## GTTDroid 1.0.0 — محطة من موسيقاك في ثلاث لمسات

ستوديو الراديو خرج من التجربة. بيستبدل موسيقى محطة موجودة في اللعبة على نسخة
عادية من متجر Play: من غير روت، ومن غير AndroidModLoader، ومن غير APK معدّل.

**متجرَّب على موبايل حقيقي:** Oppo A15، أندرويد 10 (API 29)، رام 2–3 جيجا،
تخزين 32 جيجا فيه حوالي 1.4 جيجا فاضية، GTA: SA إصدار 2.00 — اخترت تجميعة،
دست Apply، فتحت اللعبة، والمحطة شغّلت الأغاني في العربية من غير أي مشكلة.

### ستوديو الراديو

* **ملف `.osw` الأصلي، متعدّل في مكانه.** كلام الـ DJ والفواصل والأسماء
  بتفضل زي ما هي بايت ببايت؛ بس الخانات الكبيرة هي اللي بتتغير.
* **من غير أي تكرار.** كل خانة بتستخدم نفس الأغنية بتشاور على نفس البايتات،
  فتجميعة 53 ميجا بتكلّف ~53 ميجا بدل 16 × 53.
* **بث مباشر، من غير فك ضغط.** المحطة بتتقرا من `main.*.obb` أو من
  `files/audio/STREAMS` أو من مجلد SAF اللي إنت اخترته، وتتكتب مرة واحدة في
  `<CODE>.osw.tmp` وبعدها بتتسمّى مكانها. مفيش نسخة مؤقتة في الكاش، ومفيش
  ملف مؤقت بيفضل بعد ما الشغل يخلص.
* **شيل الـ tags أوتوماتيك.** ID3v2 (وكمان صورة الغلاف اللي Snaptube بيحطها)
  وID3v1 بيتشالوا وقت التجميع.
* **تحويل على مقاس الخانة.** `minimp3` بيفك الترميز، ومُعيد عيّنات windowed-sinc
  و`shine` بيعيدوا الترميز بنفس معدل العيّنات وعدد القنوات بتاع الخانة، فملف
  44.1 كيلو ستيريو بيشتغل بالسرعة والنغمة الصح بدل ما يطلع بطيء. مبني `-O2`
  في كل النسخ، حتى Debug.
* **رجوع من غير نسخة زيادة.** *رجّع الراديو الأصلي* بيسحب `<CODE>.osw` الأصلي
  من الـ OBB، أو بيرجّع النسخة الاحتياطية الخاصة، الأرخص فيهم؛ وملف علامة بيقول
  إيه اللي حصل.
* **`verifyInstalled()`.** بعد الكتابة الملف اللي اتكتب بيتفتح تاني ويتحسب
  من الأول قبل ما التطبيق يقول "تم"، فأي نسخة ناقصة تبقى خطأ واضح مش تنصيب
  نصّه بايظ.
* **اختار ملفات MP3.** بس الأغاني اللي بتعلّم عليها هي اللي بتوصل للمحطة؛
  وأي ملف مش مقروء بيتقال عليه بدل ما العملية كلها تفشل.
* **المساحة معروفة قبل الكتابة.** التقدير بيظهر الأول وزر Apply بيتقفل لو
  مش هيكفي؛ ولو النواة رجّعت `ENOSPC` الرسالة بتقول نفس الأرقام و"مفيش حاجة
  اتغيرت".

### الراديو المخصص (إضافة AML)

* `gtt-radio-plugin`: محطة AML بلغة C++ بتتظبط من `gtt_radio.ini`، مربوطة بـ
  `CAudioEngine` في SA 2.00، بتفك بالـ `minimp3` وبتشغّل عبر OpenSL ES.
* إعادة فحص تلقائية للمجلد: الأغاني اللي اتضافت أو اتشالت أو اتعدّلت بتظهر
  كـ `+N / -M / ~K`، والملفات اللي اتغيرت بس هي اللي بتتعاد تعبئتها.
* أنماط التشغيل: `random` و`sequential` و`radio` (بداية بـ seed، بعدها
  ترتيب ولفّ).
* **التجربة على جهاز مع AML لسه متأجلة** — الإضافة بتتبني للـ ABIs الاتنين
  واختباراتها على الكمبيوتر ناجحة، بس ما اشتغلتش على AML حقيقي في موبايل.
  ستوديو الراديو مش محتاجها.

### النواة والأدوات

* `gtt-core`: باتشر STORE-ZIP/OBB جراحي في مكانه (`list` و`replace` و
  `compact`)، وقارئ/كاتب `.osw` + `.osw.idx`، وتحويل صوت، وI/O بث بمساحة
  64 كيلوبايت — حوالي **3.5 ميجا رام** وقت تعديل OBB.
* `gtt-cli` لكل العمليات، فمش محتاج التطبيق تجرب بيه.

### اللغة والهوية

* واجهة إنجليزي وعربي كاملة، مع أرقام ومسارات وأحجام صح في الاتجاه من اليمين
  للشمال.
* شعار `GTT` والأيقونة التكيفية مرسومين من خط **Chomsky** (رخصة SIL OFL 1.1)،
  وأيقونات نقطية (bitmap) للّانشرات القديمة في أندرويد 5–7.

### المنصات

* **أندرويد 5.0+ (API 21)** على `armeabi-v7a` و`arm64-v8a`.
* أندرويد 11+ يقدر يستخدم **Shizuku** (تطبيق رسمي منفصل) للكتابة في
  `Android/data`؛ وقبله التطبيق بيطلب الصلاحيتين مرة واحدة. Shizuku عمره ما
  بيتحمّل في مسار بيشتغل تحت API 29.
* منح مجلد SAF كبديل من غير روت في كل الأجهزة.

### الرخصة

GPL-3.0-or-later. مفيش إعلانات، مفيش تتبّع، ومفيش أي أصول من اللعبة — المستودع
فيه شيفرة ووثائق وبيانات اختبار مُصنّعة بس.

<!-- release:v1.0.0:end -->

### Added

* Radio Studio: install a compilation into an existing station (`.osw` +
  `.osw.idx`), with an exact size estimate, one-payload dedupe, ID3 strip,
  slot-matched conversion and a verified write.
* `gtt-core`: `gtt_osw_rebuild[_estimate[_bytes]]`, `gtt_osw_detect_profile`,
  `gtt_convert_stream`, `gtt_stream_window_open`, `gtt_zip_find_station`,
  `gtt_zip_collect_stream_samples`, `GTT_ERR_NO_SPACE`.
* `gtt-radio-plugin`: AML C++ station with manifest auto-rescan and three
  playback modes.
* `gtt-cli`: `osw apply`, `osw estimate`, `osw convert`, `osw profile`.
* Android 5.0 support (`minSdk 21`), `data/ShizukuBridge.kt` so no Shizuku class
  is loaded below API 29, bitmap launcher icons for API 21–25.
* `README.ar.md`, `CHANGELOG.md`, `docs/RELEASING.md`, and the tag-driven
  `.github/workflows/release.yml`.
* Release builds are R8-minified and shrink resources; signing is read from the
  environment and never committed.

### Changed

* `minSdk` 24 → 21; Compose BOM 2024.12.01, `core-ktx` 1.15.0, lifecycle 2.8.7,
  navigation-compose 2.8.5.
* `versionCode` 1 → 10000 (`major * 10000 + minor * 100 + patch`).
* Theme split into `values` / `values-v23` so `windowLightStatusBar` never leaks
  into API 21–22.

### Fixed

* Audio frames dropped at 64 KiB buffer boundaries (the decode loop now only
  starts a frame when a whole one fits, plus a health check that refuses empty
  or short output).
* `DocumentsContract.isTreeUri` (API 24) replaced by an equivalent check below
  API 24.
* 32-bit bionic before API 24 has no 64-bit `fseeko`/`ftello`; the JNI library
  ships its own that refuse offsets past 2 GB with `EOVERFLOW` instead of
  truncating.

### Known limits

* 32-bit (`armeabi-v7a`) builds address an OBB through a 32-bit `off_t` in
  `fd_stream.cpp`, so a station past the 2 GB mark of a very large OBB fails
  with an I/O error rather than reading the wrong bytes. 64-bit devices are
  unaffected.
* The AML plugin has not been run against the live AML runtime on a device.
* Shizuku's shell placement is only exercised through its client API surface in
  tests.

## Earlier work

Before 1.0.0 the repository was developed without tags; `git log` is the record.
The milestones M1–M3 (core library, AML plugin, Android app) are the commits
leading here.
