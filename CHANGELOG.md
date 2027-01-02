# Changelog

All notable changes to GTTDroid. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

The block between the `release:vX.Y.Z` markers of each section is what
`.github/workflows/release.yml` attaches to that tag's GitHub Release, so it is
written for someone reading the release page, in English and Arabic.

## [1.2.0] - 2026-12-29

`1.1.0` was cut as an experimental CI build and never tagged; everything in it
is part of this release. The headline is the archive layer: a real Oppo A73
running GTA: SA `2.11.277` had all twelve stations on disk and GTTDroid still
said "no station archive found", because that APK is ZIP64 and its `.osw`
assets are DEFLATE.

### Added

* **AIO installs work.** GTA: SA `2.11.277` (2.46 GB) ships without
  `main.*.obb`; its station archives live in `base.apk`. `RadioInstaller` now
  tries the OBB, then the installed APK (`sourceDir` plus every
  `splitSourceDirs`), then `files/audio/STREAMS`, all through the same
  byte-range window. Nothing is extracted and the 2.46 GB APK is never copied.
  A lookup that fails lists every path tried, its readability, the entry count
  and the `.osw` names each archive holds, and the banner quotes the native
  refusal instead of hiding it behind "not found".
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

* **"Station archive not found" on a real Oppo A73 (AIO 2.11.277), with all
  twelve stations present.** Two gaps in gtt-core, both hit by that archive:
  the ZIP reader only understood ZIP32, and extraction only understood STORE
  entries. A 2.46 GB APK has its Central Directory past 2 GiB, so the EOCD was
  rejected before a single name was read (`GTT_ERR_ZIP64` was swallowed and the
  UI said "not found"); an APK built with default compression stores
  `assets/audio/streams/*.osw` as DEFLATE (aapt2's no-compress list does not
  cover `.osw`), which no byte-range window can read. gtt-core now reads
  ZIP64 (EOCD64, locator, `0x0001` extras, 64-bit offsets) and inflates DEFLATE
  entries in 64 KiB windows of its own, so `mh.osw` is found at any offset and
  read without loading the archive into RAM. ZIP64 stays read-only for
  replace/compact, which rewrite 32-bit fields. New tests build a sparse
  2.3 GB archive (ZIP32 and ZIP64) and a 512 KiB DEFLATE stream; both prove
  the lookup and flat RSS.
* **"Not installed" on an Oppo A73 that had GTA: SA installed.** Since
  Android 11 the package manager hides every app the calling manifest does not
  name, so `getApplicationInfo()` throws `NameNotFoundException` for an
  installed game — Technical details read
  `com.rockstargames.gtasa: not installed` against a phone running `2.11.277`.
  `<queries>` listed only Shizuku. It now lists the game too, which also
  repairs **Open game** (it uses `getLaunchIntentForPackage`, which needs the
  same visibility). `GameApk.refusal` names the three possible reasons —
  invisible/not installed, hidden under a cloned or repacked id, or installed
  but reporting no APK path — and the report prints it instead of a bare "not
  installed". A JVM test compares `GamePaths.PACKAGE` with the `<queries>`
  block, and CI checks `aapt2 dump xmltree` on the built APK.
* **`copy=cp failed` on a phone where Shizuku was READY.** Shizuku runs
  commands as `uid 2000` (`adb shell`), which cannot open this app's private
  folder (`/data/user/0/<app>`, mode 0700, SELinux `app_data_file`), so
  `cp /data/user/0/…/station_stage/MH/MH.osw …/STREAMS/MH.osw` could never
  work however good the grant was. The app now opens the staged file itself
  and streams it into the shell's stdin in 64 KiB windows
  (`mkdir -p … && cat > <dst>.tmp && mv -f <dst>.tmp <dst>`), for the `.osw`,
  the `.osw.idx` and `gtt_radio.ini`, with backups streamed the other way via
  `cat`. Exit codes and the shell's `stderr` reach Technical details
  (`write MH.osw: exit=1: Permission denied` instead of a bare `cp failed`),
  the staged pair is verified locally before it is sent, the landed size is
  confirmed with `wc -c`, a failed transfer never leaves `<dst>.tmp` behind,
  and a failure after the rename puts the backed-up original back. Installs
  also use the lower-case `streams` folder when the game's own install has one,
  so an AIO 2.11.277 does not get a second folder it never reads.
* **The banner showed "not found" for archives that were found but
  unreadable.** `InstallException` now carries the native one-liner
  (`GTT_ERR_…: …`), the banner prints it, and Technical details repeats it
  above the archive-by-archive report.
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

<!-- release:v1.2.0:start -->

## GTTDroid 1.2.0 — the station is found on the A73 too

Two fixes in the archive layer, both found on a real phone. A 2.46 GB AIO build
of GTA: SA is past 2 GiB before its first station and ships its `.osw` files
compressed, and GTTDroid handled neither: it could only read ZIP32 and only
extract uncompressed entries. The result was the worst kind of message — "no
station archive found" about archives that were right there, with ZArchiver
listing all twelve.

* **ZIP64, read.** EOCD64, its locator, the `0x0001` extra field and 64-bit
  offsets. Any AIO APK at any size now lists and extracts. In-place
  replace/compact still refuse ZIP64, because they rewrite 32-bit fields.
* **DEFLATE, inflated in 64 KiB windows.** `aapt2` compresses every asset that
  is not on its no-compress list, and `.osw` is not on it. gtt-core now carries
  its own inflater (flat RSS, 32 KiB history), so a DEFLATE station in an APK
  is read instead of reported missing.
* **The game is visible to the app again.** Android 11+ hides any package the
  manifest does not name, so a phone with GTA: SA installed reported
  `com.rockstargames.gtasa: not installed` and **Open game** did nothing.
  `<queries>` now lists the game alongside Shizuku, and a CI step asserts it
  with `aapt2 dump xmltree` on the built APK.
* **The banner tells the truth.** `InstallException` carries the native
  one-liner (`GTT_ERR_…: …`), so "found but unreadable" no longer reads as
  "not found"; Technical details repeats it above the archive report.
* **Shizuku installs work on the A73.** Shizuku is `uid 2000`, which cannot
  read GTTDroid's private staging folder, so placing a rebuilt station failed
  with `cp failed` while Home said READY. The archive is now streamed into the
  shell (`cat >`), verified before sending, size-checked with `wc -c`, and a
  failure quotes the shell's own reason instead of just "copy failed".
* Also in 1.2.0, from the 1.1.0 CI build: AIO installs (no `main.*.obb`),
  Shizuku no longer reported `NOT_RUNNING` while it runs, and the Arabic
  storage card no longer prints `أندرويد d$1%`.

Still no root, still no game assets in the repository, still GPL-3.0-or-later.

---

## GTTDroid 1.2.0 — المحطة بتتلاقى على A73 كمان

إصلاحين في طبقة الأرشيف، الاتنين اتلاقوا على موبايل حقيقي. نسخة AIO من
GTA: SA بحجم 2.46 جيجا بتعدّي 2 جيجا قبل أول محطة، وبتشحن ملفات `.osw`
مضغوطة، وGTTDroid ما كانش بيعرف يقرا الاتنين: كان بيقرا ZIP32 بس، وكان
بيستخرج الملفات غير المضغوطة بس. النتيجة كانت أسوأ رسالة ممكنة — «لم يُعثر
على أرشيف المحطة» عن أرشيفات موجودة فعلًا، وZArchiver بيعرض الاتناشر محطة.

* **ZIP64 للقراءة.** EOCD64 واللوكيتر وحقل `0x0001` والإزاحات 64-بت. أي APK
  AIO بأي حجم بقى بيتسرد ويتفك. التعديل في المكان وcompact لسه بيرفضوا
  ZIP64، لأنهم بيعيدوا كتابة حقول 32-بت.
* **DEFLATE بفك ضغط في نوافذ 64 كيلو.** `aapt2` بيضغط كل ملف مش في قائمة
  «ماتضغطهوش»، و`.osw` مش فيها. gtt-core بقى فيه فاك ضغط خاص بيه (ذاكرة
  ثابتة، تاريخ 32 كيلو)، فمحطة DEFLATE جوّه APK بتتقرا بدل ما تتقال مفقودة.
* **اللعبة بقت ظاهرة للتطبيق.** أندرويد 11+ بيخفي أي حزمة مش مذكورة في
  `AndroidManifest`، فكان موبايل فيه GTA: SA مثبت بيقول
  `com.rockstargames.gtasa: not installed`، وزرار **افتح اللعبة** ما كانش
  بيعمل حاجة. `<queries>` بقى فيه اللعبة جنب Shizuku، وخطوة في CI بتتأكد
  من ده بـ `aapt2 dump xmltree` على الـ APK المبني.
* **التثبيت بـShizuku بقى شغّال على A73.** Shizuku بيشغّل الأوامر بـ
  `uid 2000` (زي `adb shell`)، ومش قادر يفتح مجلد التطبيق الخاص
  (`/data/user/0/<app>`)، فكان `cp` من مجلد التحضير بيفشل بـ`cp failed`
  رغم إن Shizuku READY. دلوقتي التطبيق بيقرا الملف بنفسه وبيبعته في stdin
  بتاع الشل بنوافذ 64 كيلو (`cat > <dst>.tmp && mv -f`)، لنفس الحاجة
  `.osw` و`.osw.idx` و`gtt_radio.ini`، والنسخ الاحتياطي بيتسحب بـ`cat`.
  كود الخروج ورسالة `stderr` بتوصل للتفاصيل التقنية (`exit=1: Permission
  denied` بدل `cp failed`)، والزوج بيتأكد محليًا قبل ما يتبعت، والحجم بعد
  النقل بيتأكد بـ`wc -c`، وأي فشل بيرجّع الأصل من الباكب. ولو المجلد
  `streams` بالحروف الصغيرة موجود، التثبيت بيستخدمه هو.
* **اللافتة بتقول الحقيقة.** `InstallException` بقى شايل سطر المكتبة الأصلية
  (`GTT_ERR_…: …`)، فـ«موجود بس مش مقروء» مش هيتقري «مش موجود»؛
  والتفاصيل التقنية بتعيده فوق تقرير الأرشيفات.
* وكمان في 1.2.0، من بناء 1.1.0 التجريبي: تثبيت AIO (من غير
  `main.*.obb`)، وShizuku مش بيقول `NOT_RUNNING` وهو شغّال، وكارت التخزين
  بالعربي مش بيطبع `أندرويد d$1%` خلاص.

لسه من غير روت، ولسه مفيش أي أصول لعبة في المستودع، ولسه GPL-3.0-or-later.

<!-- release:v1.2.0:end -->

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
