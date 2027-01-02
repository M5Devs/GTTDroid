<p align="center">
  <a href="https://github.com/M5Devs/GTTDroid">
    <img src="docs/assets/gtt_logo.svg" alt="GTTDroid" width="300">
  </a>
</p>

<h1 align="center">صندوق أدوات جراند ثفت أوتو لأندرويد</h1>
<p align="center"><em>أدوات تعديل لإصدارات أندرويد من GTA: San Andreas</em></p>

<p align="center">
  <a href="https://github.com/M5Devs/GTTDroid/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/M5Devs/GTTDroid/actions/workflows/ci.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="License: GPL-3.0-or-later" src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue"></a>
  <img alt="Platform" src="https://img.shields.io/badge/platform-Android%205.0%2B-3DDC84">
  <img alt="No assets" src="https://img.shields.io/badge/game%20assets-none-lightgrey">
</p>

<p align="center">
  <a href="README.md">English README</a> ·
  <a href="https://github.com/M5Devs/GTTDroid/releases">الإصدارات (Releases)</a> ·
  <a href="CONTRIBUTING.md">دليل المساهمة</a>
</p>

GTTDroid صندوق أدوات حر لتعديل إصدارات أندرويد من لعبة *Grand Theft Auto: San Andreas*
(وبعدين ألعاب تانية إن شاء الله). مقسّم لقطع صغيرة، كل واحدة تنفع لوحدها، عشان
الشغل التقيل يتشارك بين واجهة أندرويد، وواجهة ديسكتوب، والناس اللي بتحب الـ CLI.

**باختصار: تحطّ موسيقاك في محطة راديو موجودة في اللعبة في ثلاث لمسات.**
من غير روت، من غير إعلانات، ومن غير أي أصول من اللعبة.

اتعمل أساسًا للموبايلات الضعيفة: رام 2–3 جيجا وتخزين 32 جيجا زي Oppo A15،
بمساحة فاضية حوالي 1.4 جيجا. كل حاجة بتشتغل بالبث (streaming) وبأحجام صغيرة،
فمفيش حاجة بتتحمّل كلها في الرام ولا بيتعمل ملف مؤقت كبير.

| المكوّن | المرحلة | الحالة | بيعمل إيه |
|---|---|---|---|
| [`gtt-core`](gtt-core/) | M1 | **المستودع ده** | مكتبة C11/C++17 محمولة: باتشر STORE-ZIP/OBB جراحي، وقارئ/كاتب أرشيف صوت `.osw`. مفيش أي اعتماد على أندرويد أو JNI. |
| [`gtt-radio-plugin`](gtt-radio-plugin/) | M2 | متعمل | إضافة راديو مخصص لـ AML بلغة C++. |
| [`app-android`](app-android/) | M3 | متعمل | واجهة Kotlin + Jetpack Compose مع جسر JNI رفيع فوق `gtt-core`. |

## قيود التصميم

`gtt-core` مستهدفة الأجهزة الضعيفة (رام 2–3 جيجا، تخزين eMMC 32 جيجا):

* **بث بس.** مفيش ملف بيتقرا كله في الذاكرة؛ كل الـ I/O بيعدّي على طبقة
  "stream" قابلة للتحريك، وبمساحة ثابتة 64 كيلوبايت.
* **من غير مكتبات خارجية.** حساب CRC-32 وقراءة ZIP وفحص الصوت مكتوبين هنا؛
  المحتاجين بس مكتبة C القياسية وملفات POSIX/Win32.
* **من غير مسارات.** اللي بينادي هو اللي بيوفّر `gtt_stream`؛ تطبيق أندرويد
  بيوصّل ملفات SAF/Shizuku، والنسخة المحلية بتستخدم `FILE*` للـ CLI والاختبارات.
* **واجهة C.** الهيدرز متوافقة مع C: مقابض معتمة (opaque handles) وأكواد
  خطأ واضحة، فتقدر تستخدمها من JNI أو C أو C++.

## بناء `gtt-core`

محتاج: CMake ≥ 3.16، ومترجم C11 وC++17.

```sh
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

بيطلعلك:

* `build/libgtt_core.a` — المكتبة الثابتة،
* `build/gtt-cli` — أداة سطر أوامر صغيرة للتجربة،
* `build/tests/*` — اختبارات الوحدة مسجّلة في CTest.

كل الأهداف بتتبني بـ `-Wall -Wextra` (زوّد `-DGTT_WARNINGS_AS_ERRORS=ON` لو
عايز `-Werror`).

ملاحظة محمولية واحدة: bionic 32-بت قبل API 24 ماعندهاش `fseeko`/`ftello` بعرض
64 بت، فالبناء المستقل لـ `gtt-core` لـ 32-بت محتاج `android-24` أو أحدث. تطبيق
أندرويد بيدعم `android-21` لأنه بيوفّر الدالتين بنفسه في
`app-android/app/src/main/cpp/stdio_off64_compat.c`.

```sh
cmake -S gtt-core -B build-android \
      -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 \
      -DGTT_BUILD_TESTS=OFF -DGTT_BUILD_CLI=OFF
```

## استخدام `gtt-cli`

```sh
# ZIP / OBB
gtt-cli zip list    assets.obb
gtt-cli zip extract assets.obb models/gta3.img models/gta3.img
gtt-cli zip replace assets.obb models/gta3.img new_gta3.img
gtt-cli zip compact assets.obb assets.compact.obb

# أرشيفات .osw
gtt-cli osw info   GENRL.osw GENRL.osw.idx
gtt-cli osw list   GENRL.osw GENRL.osw.idx
gtt-cli osw list   VANILLA.osw                  # من غير .idx: نسخة الـ OBB الأصلية
gtt-cli osw pack   ./GENRL GENRL.osw            # --all بيحتفظ بكل الملفات
gtt-cli osw profile GENRL.osw -                  # الخانات بتشتغل بأي معدل
gtt-cli osw apply  GENRL.osw - ./my-music out.osw   # إعادة بناء مع الحفاظ على الخانات
gtt-cli osw apply  GENRL.osw - ./my-music out.osw --rate 32000 --channels 1
gtt-cli osw estimate GENRL.osw - ./my-music      # حجم الناتج، من غير كتابة
gtt-cli osw convert in.mp3 out.mp3 --rate 32000 --channels 1   # ملف واحد
gtt-cli osw unpack GENRL.osw GENRL.osw.idx ./GENRL-out   # --force بيستبدل

# متفرقات
gtt-cli crc32 assets.obb
```

## راديو مخصص في ثلاث لمسات (تطبيق أندرويد)

التطبيق بيكتب موسيقاك جوّه محطة موجودة في GTA: SA: بيقرا `<CODE>.osw` الأصلي
من `files/audio/STREAMS` (أو من `main.*.obb` مباشرة)، بيعيد بناءه بحيث الخانات
الكبيرة بس اللي تتغير، وبيكتبه تاني مع `.osw.idx` مطابق. كلام الـ DJ والفواصل
وأسماء المحطة بتفضل زي ما هي بايت ببايت، والـ tags (ID3v2/ID3v1) بتتشال وقت
التجميع، والملف الأصلي بيتحفظ في مجلد التطبيق الخاص عشان "رجّع الراديو الأصلي"
يشتغل دايمًا.

التخزين هو الجزء اللي كان بيوجع في موبايل فيه 1.4 جيجا فاضية وتجميعة 53 ميجا:

* **نسخة واحدة، مش نسخة لكل خانة.** كل خانة بتستخدم نفس الأغنية بتشاور على نفس
  البايتات (gtt-core بيشيل التكرار)، فتجميعة 53 ميجا بتكلّف ~53 ميجا بدل
  الخانات × 53 ميجا؛
* **من غير نسخ وسيطة.** المحطة بتتقرا من نافذة بايتات: من `audio/STREAMS`، أو
  من مجلد SAF اللي إنت منحته، أو من `main.*.obb` مباشرة، والناتج بيتكتب مرة
  واحدة في `<CODE>.osw.tmp` جنب الهدف وبعدها بيتسمّى مكانه. مفيش فك ضغط في
  كاش التطبيق؛
* **الحجم معروف قبل الكتابة.** `oswEstimate` بيرجّع حجم `.osw` و`.idx` من
  هيدرات الأغاني (دقيق إلا لو فيه تحويل)، فالشاشة بتقول
  "محتاج ~68 ميجا - فاضي 1.4 جيجا" وزر Apply بيتقفل بدل ما يفشل في النص؛
  ولو النواة رجّعت `ENOSPC` بيتحوّل لـ `GTT_ERR_NO_SPACE` بنفس الأرقام، ومش
  بيطلب منك تمسح ملفاتك؛
* **تدوير ذكي للـ OBB.** المحطات بتتلقى من غير ما تفرق بين حروف كبيرة وصغيرة،
  و`\` زي `/`، وبيجرّب `audio/streams/<CODE>.osw` وبعدها `streams/<CODE>.osw`
  وبعدها `<CODE>.osw` في الجذر؛ ولو مفيش حاجة لقيها بيسجّل مسارات `.osw` اللي
  موجودة فعلًا في الـ OBB.

1. اختار مجلد فيه ملفات MP3/WAV وشيل علامة اللي مش عايزه: الأغاني المختارة بس
   هي اللي بتوصل للمحطة.
2. اختار المحطة (Radio Los Santos مختارة قبل كده).
3. دوس *Apply* وبعدها *Open GTA: SA*.

### ليه الأغاني كانت بتشتغل بطيء

خانة الراديو في GTA: SA موبايل بتشغّل صوت MPEG على معدل العيّنات وعدد القنوات
اللي جوه الفريمات نفسه: 32 كيلو مونو و44.1 كيلو ستيريو بيشتغلوا بسرعة ونغمة
مختلفة. من إصدار `0.4`، gtt-core بيقرا الشكل من خانات المحطة نفسها
(`gtt_osw_detect_profile`) وبيحوّل كل أغنية مش على المقاس ده: فك ترميز
(minimp3)، إعادة عيّنات، إعادة ترميز (shine) على معدل الخانة، بنوافذ 64 كيلو،
فملف 44.1 كيلو ستيريو بيتحمّل من النت بيشتغل بالظبط زي الأغنية الأصلية اللي
استبدلها. والخانات اللي مش بتتقري بيرجع لـ 32 كيلو مونو، وده اللي المحطات
بتستخدمه. الشاشة بتقول القرار ("44.1 kHz Stereo ← 32 kHz Mono، اتحوّلت
أوتوماتيك")، والصف المتقدم بيسمحلك تجبر شكل معيّن لو الـ APK معدّل. ولأن
التحويل بيغيّر الحجم، التقدير بيتعلّم كـ "تقريبي" (`oswEstimate` بيرجّع
`approximate=1`).

أندرويد 11+ بيخفي `Android/data`، فالتطبيق بيطلب مرة واحدة مجلد `files` بتاع
اللعبة من منتقي النظام؛ مفيش روت، مفيش Shizuku، مفيش AML.

## طريقتين تدخّل بيهم موسيقاك في اللعبة

| | **ستوديو الراديو** (`.osw` الأصلي) | **الراديو المخصص** (إضافة AML) |
|---|---|---|
| محتاج روت | لا | لا |
| محتاج AndroidModLoader | **لا** | أيوه |
| بيشتغل على APK عادي | **أيوه** | بس مع نسخة AML |
| بيعمل إيه | بيعيد بناء محطة موجودة بحيث خانات الأغاني تبقى بتاعتك، وكلام الـ DJ والفواصل بيفضلوا | بيضيف محطة زيادة بتتظبط من `gtt_radio.ini` |
| الصوت بيتخزن فين | جوّه `.osw` + `.osw.idx` بتاع اللعبة | مجلد اللعبة بتقدر تقرا منه (زي `/sdcard/Music/...`) |
| تكلفة التخزين | نسخة واحدة من الأغاني المختارة | نسخة واحدة في المجلد ده |
| رجوع | أيوه — *رجّع الراديو الأصلي* | أيوه — امسح `gtt_radio.ini` |
| الحالة | **شغال دلوقتي** | محتاج AML متثبّت |

ابدأ بستوديو الراديو: هو الطريق اللي بيشتغل على نسخة عادية من المتجر.

## خطة الطريق

| المرحلة | النطاق | الحالة |
|---|---|---|
| **M1** | `gtt-core`: باتشر STORE-ZIP/OBB جراحي، قارئ/كاتب `.osw`/`.osw.idx`، CLI، اختبارات | خلص |
| **M2** | `gtt-radio-plugin`: محطة AML بلغة C++ (`gtt_radio.ini`) | خلص |
| **M3** | `app-android`: واجهة Kotlin + Compose، جسر JNI، تنصيب من غير روت | خلص |
| **M4** | باتشر AML + CLEO محلي، وتقسيم APK المدمج | مخطط |
| **M5** | مدير مودات مع أرشيف `IMG` ومعالجة `texdb` | مخطط |
| **GTTDesk** | واجهة ديسكتوب فوق `gtt-core` (نفس واجهة C، من غير أندرويد) | مخطط |

## أصول اللعبة

**المستودع ده مافيهوش أي أصول من اللعبة، وعمره ما هيكون فيه.** محتاج نسخة
قانونية من اللعبة عندك عشان تستخدم الأدوات على ملفاتها. المستودع فيه شيفرة
ووثائق وبيانات اختبار مُصنّعة بتتعمل وقت البناء بس.

## البناء والاختبار في شاشة واحدة

```sh
# gtt-core: المكتبة والأداة والاختبارات
cmake -S gtt-core -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j && ctest --test-dir build --output-on-failure

# gtt-core مع AddressSanitizer + UndefinedBehaviorSanitizer
cmake -S gtt-core -B build-asan -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build build-asan -j && ctest --test-dir build-asan --output-on-failure

# gtt-radio-plugin: اختبارات الكمبيوتر + ملف AML
cmake -S gtt-radio-plugin -B build-plugin -DCMAKE_BUILD_TYPE=Release
cmake --build build-plugin -j && ctest --test-dir build-plugin --output-on-failure

# app-android: اختبارات الوحدة + APK للتصحيح
cd app-android && ./gradlew testDebugUnitTest assembleDebug
```

تفاصيل المساهمين (الأدوات، الترجمة، إعادة توليد الشعار) في
[`CONTRIBUTING.md`](CONTRIBUTING.md)، والقواعد اللي ممنوع تتكسر — لوكيل ذكاء
اصطناعي أو لإنسان — في [`AGENTS.md`](AGENTS.md).
والتغييرات في كل إصدار في [`CHANGELOG.md`](CHANGELOG.md).

## دعم المشروع

GTTDroid برنامج حر تحت GPL وهيفضل كده. لو وفّر عليك إعادة تنصيب، تقدر
[تعزمنا على قهوة](https://www.buymeacoffee.com/gttdroid) — مش شرط أبدًا،
ومقدَّرة على أي حال.

## الوثائق

* [`gtt-core/docs/OSW_FORMAT.md`](gtt-core/docs/OSW_FORMAT.md) — شكل `.osw` /
  `.osw.idx` الثنائي بعد التحقق منه.
* [`gtt-core/docs/ZIP_OBB.md`](gtt-core/docs/ZIP_OBB.md) — الباتشر بيعمل إيه
  ومش بيدعم إيه.
* [`docs/RELEASING.md`](docs/RELEASING.md) — إزاي تعمل مفتاح توقيع وإصدار رسمي.
* [`CHANGELOG.md`](CHANGELOG.md) — تاريخ الإصدارات (إنجليزي + عربي).

## شيفرة خارجية

`gtt-core` جوّاها مجموعتين من ملفات خارجية من غير تعديل — minimp3 (CC0) لفك
الترميز و shine (LGPL-2.0-or-later) لإعادة الترميز — والاتنين مستخدمين في
محوّل الصوت بس. النسخ وروابط المصدر وليه الرخص دي متوافقة مع GPL-3.0 في
[`gtt-core/third_party/NOTICE.md`](gtt-core/third_party/NOTICE.md).

شعار `GTT` وأيقونة التطبيق رسوم متتبَّعة من خط **Chomsky** (SIL OFL 1.1)
بأداة `tools/gen_logo.py`؛ مفيش ملف خط بيتشحن ولا مطلوب. التفاصيل في
[`THIRD_PARTY.md`](THIRD_PARTY.md).

## الرخصة

GPL-3.0-or-later. نص GPLv3 كامل في [`LICENSE`](LICENSE).
