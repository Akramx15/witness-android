# The Witness — Android native port: خطة تنفيذ

> مشروع شخصي. الهدف: تشغيل اللعبة على S23 Ultra **بشكل أصلي** (ARM64، بلا Wine/Box64/محاكي).
> آخر تحديث: 2026-11-10

## الحالة الحالية (وقائع)

| العنصر | الحالة |
|---|---|
| APK الأصلي (SHIELD v62) | موجود، `C:/Users/A/Downloads/Compressed/the-witness-v62-full-www.androidp1.com.apk` (8.9MB) |
| `libwitness_android64F.so` | 8.1MB، ELF64 AArch64، 133 استيراد GL/EGL، 12944 رمز مُصدَّر |
| `libnvsi.so` | 76KB — يستورد TSEC من `libtsec_wrapper.so` (غير موجود على Qualcomm) |
| OBB (بيانات اللعبة) | **مفقود** (1.31GB + patch 878MB) — لا تشغيل بدونه |
| المطلوب فعليًا من الـGPU | ديسكتوب OpenGL 4.x: `ARB_direct_state_access`، `ARB_buffer_storage`، `NV_bindless_texture`، `NV_vertex_buffer_unified_memory`، `NV_bindless_multi_draw_indirect` |
| المانيفست | يطلب `com.nvidia.feature.opengl4`، `com.nvidia.nvsi.gpu.family_003`، `com.nvidia.nvsi.version.v2` |
| الجهاز | SM-S918B، Adreno 740، GLES 3.2، Vulkan 1.3، صفحة 4096 (لا مشكلة 16KB)، root KernelSU |

## نتيجة P0 — 2026-11-10 (مُثبتة على الجهاز)

اللعبة تثبت وتشتغل وتقرأ الـOBB، والـNVSI صار stub يشتغل. الحاجز الوحيد المتبقي:

```
eglBindAPI(0x30a2 = EGL_OPENGL_API) -> 0            ← أدرينو يرفض
eglCreateContext{MAJOR=3, MINOR=2, PROFILE_MASK=2 (compat), FLAGS=1 (debug)} -> 0x0
```

أي: المحرك يطلب **ديسكتوب OpenGL 3.2 compatibility profile**، وليس GLES. لذلك نحتاج Mesa (freedreno أو zink+Turnip) داخل التطبيق.

طريقة الحَقن المثبتة: أندرويد يحجز اسم `libEGL.so` للنظام، فأي نسخة داخل الـAPK تُتجاهل. الحل: تعديل `DT_NEEDED` داخل `libwitness_android64F.so` من `libEGL.so` إلى `libEGX.so` (نفس الطول، تعديل بايتات في `.dynstr`)، وشحن الشيم باسم `libEGX.so`. يعمل ومثبت باللوق.

## البوابات (بالترتيب — كل واحدة تقتل المشروع إذا فشلت)

- **G0** — هل تحمّل المكتبة أصلًا بعد تعطيل NVSI؟ (بدون OBB: لا شيء يعمل)
- **G1** — هل تنشئ سياق EGL ناجحًا على Mesa؟
- **G2** — أي امتدادات NV تُطلب فعليًا وقت التشغيل؟ (قياس، لا تخمين)
- **G3** — هل تعمل بدون NV_command_list / unified memory؟
- **G4** — هل الشيدرات تُترجم وتعمل (GLSL optimizer داخل المحرك)؟
- **G5** — هل الأداء والحرارة يسمحان بلعب فعلي؟

## المراحل

### P0 — قياس (يوم–يومان)
- stub لـ`libnvsi.so` (11 دالة) + إعادة تجميع APK + توقيع محلي.
- تخطي بوابات `uses-feature` على الجهار (root: permissions XML أو resetprop).
- Frida على `eglGetProcAddress`/`eglCreateContext` من rea-hub → قائمة الامتدادات المطلوبة بالاسم.
- مخرج: تقرير G2/G3، وأول نقطة فشل حقيقية.
- تقدير: 6–10 ساعات وكيل.

### P1 — مشغّل GL 4.x داخل التطبيق (2–4 أسابيع)
- Mesa لـaarch64-Android: **freedreno/KGSL** أولًا (GL 4.6 نيتف، بلا ضريبة Vulkan)، و**zink+Turnip** كبديل.
- تغليف `libEGL_mesa`/`libGLESv3` داخل APK، `patchelf --set-rpath $ORIGIN`، حل تعارض الاسم مع EGL النظام.
- عرض إلى `ANativeWindow` (kopper الحالي ما فيه WSI لأندرويد — يلزم fork صغير à la Zalith).
- مخرج: G1 ينجح، أول frame على الشاشة.
- تقدير: 40–80 ساعة وكيل. **أعلى مخاطرة في المشروع.**

### P2 — شيم NV → ARB (1–3 أسابيع)
- interposer يعيد تسمية: `NV_bindless_texture` → `ARB_bindless_texture` (تطابق شبه 1:1)، `NV_bindless_multi_draw_indirect` → `ARB_multi_draw_indirect`.
- `NV_vertex_buffer_unified_memory` / `NV_uniform_buffer_unified_memory` / `NV_command_list`: مسار fallback أو إسكات، حسب ما يقيسه P0.
- تقدير: 20–40 ساعة وكيل.

### P3 — تصحيح المحرك (3–8 أسابيع)
- شيدرات، precision، threading، streaming الملفات المموّمة، OpenSL ES، إدخال اللمس، الحفظ.
- مخرج: G4/G5.
- تقدير: 60–150 ساعة وكيل. هنا ممكن يتوقف المشروع.

### P4 — أداء (1–2 أسبوع)
- استقرار الإطارات، الحرارة، هدف 30fps ثابت على 720p.

## الإجمالي

| البند | التقدير |
|---|---|
| ساعات وكيل | 140–310 |
| زمن فعلي | 2–4 أشهر |
| دورات وكلاء | 25–40 |
| احتمال الوصول للقائمة | ~65% |
| احتمال عالم يُرسم بأخطاء | ~40% |
| احتمال لعب فعلي 30fps | 30–40% |

العائق ليس سرعة الكتابة — بل زمن الدورة: build → تثبيت 9MB + 2.2GB OBB → تشغيل → logcat ≈ 10–30 دقيقة لكل تجربة.

## ما يحتاجه المشروع من صاحبه فقط

1. **الـOBB** (تحميل من حساب Play — لا يستطيع وكيل فعله).
2. موافقة على توقيع APK بمفتاح محلي.
3. 10 دقائق لعب حقيقي في النهاية للحكم على "قابلة للعب".

## سجل المخاطر

- freedreno على a7xx داخل APK: غير مثبت الاستقرار (Zalith يشحنه، تقارير كراش على a735).
- zink على Adreno: يعمل لكن بضريبة أداء، وبلا WSI جاهز لأندرويد.
- `NV_command_list`: لا مكافئ — لو المحرك يعتمد عليه إجباريًا، المشروع يتوقف.
- كل الأرقام أعلاه مشروطة بوجود OBB.

## تقدم 2026-11-10 (نهاية اليوم)

المسار المثبت: `libEGX.so` (غلاف EGL) + Mesa 23.0.4 kopper/zink + `libGLESvX.so` (١١٤ دالة GL مولّدة) + `libcutils` stub + `libnvsi` stub، كلها داخل الـAPK.

ما يعمل على الجهاز: zink على Vulkan أدرينو (`Engine Name: mesa zink`)، سياق GL 3.2 compatibility، سطح على ANativeWindow، makeCurrent، تجميع وربط أول ٤ برامج شيدر بنجاح.

أين توقف: شيدرات لاحقة (مثل `data/shaders/text.fx`) تفشل بـ
`extension GL_NV_gpu_shader5 unsupported`؛ وبعد تعطيل سطر الامتداد تظهر أخطاء بنيوية:
`image/sampler variables may only be declared ... uniform-qualified` — أي أن الشيدر يضع معالجات bindless داخل structs.

الخطوة القادمة: استخراج الشيدرات من الـOBB وكتابة تحويل GLSL (handle → sampler + texture unit) أو إيجاد permutation غير bindless في المحرك.

## اختراق 2026-11-10 (بعد بحث الوكلاء)

الحل الفعلي للشيدرات: **إعادة تسمية الامتدادات فقط** — لا إعادة كتابة أنواع. الشيدرات المشحونة في الـOBB (`*.ogl_shader`، ٢٧٠٩ ملفات، LZ4) تضع `sampler2D` داخل UBOs؛ وMesa ترفض `GL_NV_*` لكنها تنفّذ `ARB_bindless_texture` بنفس الميزة.

التحويل العامل (في `glShaderSource`): سطرا الامتداد → سطر `#extension GL_ARB_bindless_texture : require` واحد.

النتيجة المقاسة: **٠ فشل ترجمة**، ٣٦ شيدر + ١٢ برنامج ربطت، واللعبة دخلت حلقة الرسم (٧ دفعات drawBuffers على مدى ٢.٣ ثانية).

الانهيار الآن داخل تعريف أدرينو Vulkan نفسه: `vulkan.adreno.so+0xea434 → libzink_dri.so`. هذا نمط "zink يحتاج Turnip" المعروف.

الخطوة القادمة: تحميل Turnip (libvulkan_freedreno) بدل Vulkan النظام بنمط AdrenoTools.

## نهاية 2026-11-10 — أين وصلنا بالضبط

يعمل على الجهاز:
- zink + Turnip: `WitnessVK: turnip opened (module=vulkan)`, `instance created`, `eglCreateWindowSurface -> OK (1280x720)`.
- zink + Vulkan النظام: شيدرات تُترجم و١٢ برنامج يُربط وحلقة رسم ٢.٣ ثانية، ثم `VK_ERROR_DEVICE_LOST` داخل `vulkan.adreno.so` (خلل معروف في مُصرِّف SPIR-V حق كوالكوم مع zink — لا يوجد env يحله).

الجدار الحالي: بعد إنشاء السطح، `eglMakeCurrent` → SIGSEGV عند 0x0. Turnip على أندرويد ليس ICD؛ يفتح عبر `HAL_MODULE_INFO_SYM` ويعتمد على `libhardware` (gralloc) الذي لا يصل إليه التطبيق. الستاب الذي شحنّاه (`libhardwXre.so` → hw_get_module = -1) يكفي لتخميل المكتبة لا لتشغيل الـWSI.

الخطوة التالية المحددة (6–10 ساعات): libadrenotools — `adrenotools_open_libvulkan(..., ADRENOTOOLS_DRIVER_CUSTOM, nativeLibDir, driverDir, "libvulkan_freedreno.so", ...)` من داخل `libEGX`، وتتطلب `android:extractNativeLibs="true"` في المانيفست، ومكتباتها: libadrenotools.so, libmain_hook.so, libhook_impl.so.

مكاسب محفوظة: خط الحقن (DT_NEEDED aliases)، مولّد ١١٤ دالة GL، تحويل NV→ARB bindless، ستابات nvsi/cutils/hardware، سكربت دورة واحدة cycle.sh، وكل التحاليل في هذا الملف.

## طبقة FCL (2026-11-10، نهاية الجلسة)

ما هو موجود في FCL 1.3.4.5 (سحبته وفككته):
- `libvkshim.so` (15KB): يصدّر كل نقاط Vulkan (`vkCreateInstance`, `vkGetInstanceProcAddr`, …) ويحمّل `/system/lib64/libvulkan.so`؛ يقرأ `VKSHIM_LOADER_PATH`.
- `liblinkerhook.so` (6.6KB): يعترض `android_dlopen_ext` و`android_load_sphal_library`؛ يقرأ `DRIVER_PATH` و`DRIVER_LIB` ويستدعي `linker_ns_dlopen`.
- `libandroidnsbypass.so` (20KB): `get_escape_namespace`, `linker_ns_dlopen` (يحتاج libc++_shared).
- `libvulkan_freedreno.so` (9.4MB) — زوجهم المجرّب مع zink 23.0.4.

ما جربته: تحميل الثلاثة في constructor لـ`libEGX` + تعيين `DRIVER_PATH/DRIVER_LIB` → تحمّلت كلها لكن اعتراض `android_load_sphal_library` ما أثر (لودر النظام ظل يحمّل `vulkan.adreno.so`)، وبعدها توقف EGL عن العمل.

بديل: مُهايئ HMI الذي كتبته (`libvulkn0.so`) + Turnip 26.3 (Bloodborne) → يفتح ويمرّر gipa لكن SIGBUS أثناء `vkCreateInstance` (فولت 0x747300006c616e).

الخطوة القادمة: تقليد ترتيب FCL حرفيًا — تعيين `VKSHIM_LOADER_PATH` إلى نسخة `libvulkan.so` نشحنها بأنفسنا (من build-loader)، وتحميل linkerhook قبل vkshim، ثم اختبار.

## 2026-11-10 ليلاً — Turnip كنظام + الحالة

- مثبت `Turnip-26.2.3-MAGISK-KSU` ثم استُبدل بموديل مبني يدويًا يحمل **Banners v27.0.0-20261110-r3** (Mesa main، 8.37MB) — `ksud module install` بعد حذف مجلد الموديل القديم (رسالة Metamodule installation blocked).
- vkjson: `Turnip Adreno (TM) 740`، apiVersion 1.4.368.
- بالمقارنة مع تعريف كوالكوم: 954 شيدر تُترجم (بعد إصلاح نقل `#extension` إلى ما بعد `#version`)، ~12 إطار/ث، صفر انهيار، صفر `DEVICE_LOST`.
- **glReadPixels غير صالح على zink** (`GL_INVALID_FRAMEBUFFER_OPERATION in glReadPixels(incomplete framebuffer)`) — لا يُستخدم كدليل؛ الاختبار الصحيح: `glClearColor(1,0,0,1)+glClear` قبل swap (ظهر أحمر على الشاشة = العرض سليم).
- المحرك يقرأ أصوله (id_ranges، teleport، grass_avoidance، footsteps) ويشغّل الصوت، لكنه **لا يرفع أي تكستشر**: صفر نداء لـ`glTexImage2D/glTexStorage2D/glTextureStorage2D/glCompressedTexImage*`.
- سجل الواجهة الكامل (GLENTRY) يثبت أنه يحلّ عائلة NV_command_list وNV_shader_buffer_load وDSA. حجب NV_command_list (إرجاع NULL) لم يغيّر النتيجة.
- الخلاصة: مسار الأصول→GPU عند المحرك لا يعمل تحت Mesa؛ الشاشة سوداء بدون أي خطأ GL.

## 2026-11-11 — حالة مستقرة + أدوات تحقيق

**مثبت ويعمل:** Turnip v27 (Banners 20261110-r3، 8,371,768 بايت، md5 264aa6d6…) داخل موديل KernelSU.
تحقق: `/proc/<pid>/root/vendor/lib64/hw/vulkan.adreno.so` = نفس الحجم داخل عملية اللعبة؛ `cmd gpu vkjson` = Turnip Adreno 740.

**تصحيح مهم:** كان `cycle.sh` يعمل bind-mount لنسخة Turnip قديمة (14.3MB من /data/adb/turnip) فوق درايفر النظام عند كل تشغيل — أُزيل السطر.

**قياس pagemap (obb_touch.py):** المحرك يقرأ كل الحزم 100%، لكن `.mesh` = 0/3480، `.lightmap` = 2/28267، `.texture` = 3. أي أنه لا يجلب أي أصول للعالم.

**سجل المحرك:** `/sdcard/Android/data/com.nvidia.thekla.witness/files/log_*.txt` — فيه: `Init materials: 0.00 ms`، `Init level: 0.17 ms`، `Loaded 46343 entities`، وخطآن فقط (`Unknown material 'default'`، `Lightmap 'save_249756_00'`).

**inline hook:** بُني hook يدوي (4-byte B + island trampoline) داخل libEGX.so؛ يعمل ويتحقق (patch + readback). لكن hooking `Asset_Loader::load_asset` / `Asset_Package::load_assets` / كتالوجات التكستشر واللايتماب **لم يُطلق** (الدوال لا تُنادى في هذه الحالة) وأدّى إلى SIGSEGV عند تشغيله — لذلك عُطّل (`if (0)`) والبناء الحالي مستقر: 954 شيدر، بلا انهيار.

**الخلاصة:** المشكلة ليست الرسم ولا الشيدرات ولا التكستشرات، بل أن المحرك لا يبدأ تحميل المستوى/المواد إطلاقًا بعد تحميل الكيانات.

## 2026-11-11 (لاحقاً) — السبب الجذري للعبة + سبب السوفت ريبوت

### اللعبة: المحرك يتوقف قبل `Load campaign:` — ليست قائمة ولا إدخال
مقارنة مع سجل نسخة الـPC الحقيقي (Steam thread 412446292760261847):
```
PC:      Loaded 48716 entities → Load campaign: → world bounding box:
         → Game_Resource_Manager::on_post_load → Streaming entities: 248 clusters
         → Warm up streaming data: → (lightmap/mesh/texture loads)
Android: Loaded 46343 entities → [نهاية السجل]
```
`Load campaign`, `on_post_load`, `Streaming entities`, `Warm up streaming` = **صفر مرات** في كل سجلات الأندرويد.
`Init materials: 0.00 ms` و`Init level: 0.17 ms` **طبيعية** (تظهر بنفس القيم على الـPC).
الخلاصة: المحرك **يتوقف/يتعلّق** بين نهاية تحميل الكيانات وبداية `Load campaign` — قبل أي إدخال.
الخطوة القادمة: xref على نص `Load campaign:` + hook على الدالة التي تسبقه (ترجيح: join على ThreadPool بثلاثة عمال).

### السوفت ريبوت: SurfaceFlinger يجهض (SIGABRT) مع Turnip
- هذا الـROM يرسم عبر Vulkan: `debug.hwui.renderer=skiavk`, `RE Vulkan (Ganesh) initialized: 1`.
- Turnip لا يستورد صيغ AHB/YUV حق gralloc: `Failed to create a valid texture … format:0x7FA30C06 / 0x32315659` → `LOG_ALWAYS_FATAL` → SF يموت → إعادة تشغيل الإطار.
- قياس: 161 خطأ `kgsl CP: AHB bus error` في 3 دقائق مع Turnip، **صفر** مع المخزون.
- الحل: **حصر Turnip على تطبيق واحد** عبر bind داخل الـmount namespace الخاص بالعملية (مُثبت العزل: settings تغيّر، systemui ما تغيّر).
- ملاحظة: KernelSU يعيد تعطيل الموديل تلقائيًا بعد crash loop؛ التعطيل الدائم = `ksud module uninstall turnip-mesa`.

### الإدخال
- يد تحكم وهمية موجودة أصلًا: `Microsoft X-Box 360 pad` على `/dev/input/event13` (BTN_START=315).
- `input gamepad keyevent 108` و`sendevent` يعملان ويصلان لـInputDispatcher — لكن الإدخال غير ذي صلة بالمشكلة أعلاه.

## 2026-11-11 (later) — Turnip→zink 25.0.7 + الصوت = الانهيار الحقيقي
- **اكتشاف**: كل حزم zink/kopper الجاهزة = Mesa 23.0.4 @ `9ea0decb31`
  (FCL AAR، AngelAuraMC submodule، nerion CI، IronizedZink CREDITS) — تبديل الحزم بلا فائدة.
- **الحزمة الجديدة**: `LXK-98/zalith-voxy` release `prebuilt-libs` →
  `kopper-zink-arm64-v8a.tar.gz` = **Mesa 25.0.7** من فرع `Swung0x48/mesa` `25.0-kopper-android`.
  `libEGL_mesa.so` (597KB) يربط `libgallium_dri.so` مباشرة + `libhardware.so` ستاپ. لا `libglapi`.
  عندنا: `mesa257/` + `MESA_DIR=` في `pack_stack.py` (وlibcutils نستخدم ستاپنا لأن ستاپهم يحتاج libc++_shared).
- **انهيار 0x2bf9b4 = صوت لا رسوميات**: `Sound_Player::update_from_async_thread` →
  `Sound_Handler::count_buffered_bytes` على مؤشر Sound_Handler قمامة بعد
  `libOpenSLES: Leaving BufferQueue::Enqueue (SL_RESULT_PARAMETER_INVALID)`.
  الحل: patch أول تعليمة من الدالة إلى `ret` (عبر vaddr→file offset من program headers في `pack_stack.py`).
- **حراس الاستيراد**: `hook_fetch_next` يرفض queue=NULL أو `[queue+0x20]`=NULL؛
  `hook_mutex_lock` يتجاهل `Mutex::lock(NULL)`.
- **سبب فشل كل الـhooks سابقاً**: تُركّب عند أول نداء GL — بعد ما تُقلع خيوط المحرك.
  الحل: خيط إقلاع من `__attribute__((constructor))` يعيد محاولة dlsym ثم يركّبها.
- **النتيجة (w145)**: حيّ 6+ دقائق، **878,000** دفعة رسم، 1,095 قراءة `.mesh`،
  `Warm up streaming data`، خطأ أصل واحد، صفر SIGNAL، صفر `GL_INVALID`. **الشاشة سوداء**.
- **OBB**: لا يوجد أي `save_*_0.pkg` في main.60 ولا patch.51 (183 ملف `_asset_list.raw` فقط)
  ⇒ الحزم غير مشحونة أصلاً في نسخة archive.org؛ الـunbundle عندنا هو ما يوفّر الأصول.

## 2026-11-11 (later still) — الحزم المبنية + سبب الخروج 255
- **بناء الحزم نجح**: `build_pkgs.py` يبني 23 حزمة `save_*_0.pkg` من الفهارس + الأصول المسطّحة
  (ZIP_STORED، العضو الأول = الفهرس، أعضاء بأسماء مسطّحة). أخطاء `opening bundle file`: **23 → 0**.
- **اللعبة تخرج بنفسها** `exit(-1)` (ApplicationExitInfo: EXIT_SELF status=255) بعد ~2,280 إطار.
  المسار المثبت باعتراض `exit()` في الشيم:
  `Mesh::preload_stage` (0x44acb4) → `Device_Mesh::preload_stage` (0x4248c0) → فشل → `exit(-1)` من 0x423bc0.
- قبل الخروج مباشرة تُستدعى `glMakeNamedBufferResidentNV` (NV_shader_buffer_load، غير موجودة في Mesa).
  أُضيفت محاكاة (resident=1، العنوان = buffer<<32) لكن **الفشل بقي بنفس النقطة** ⇒ السبب داخل
  `Device_Mesh::preload_stage` وليس مجرد غياب الدالة. الخطوة: تفكيك 0x4248c0 لتحديد شرط الفشل.
- الشاشة سوداء متسقة مع هذا: العالم لا يكمل preload. العرض نفسه سليم (فلاش أحمر ظهر على الجهاز).

## 2026-11-11 (loop) — المتغيرات مستبعدة، وسبب الخروج تضييق إضافي
- loop2.sh جرّب ٦ تركيبات بيئة (baseline, FD_GRALLOC_FORCE_LINEAR=1, ZINK_DEBUG=norp,
  الاثنان, LIBGL_KOPPER_DISABLE=true, FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1)
  ⇒ **كلها نفس النتيجة**: ~٣٠ دفعة ثم `exit(-1)`، بلا انهيار. المتغيرات ليست السبب.
- سلسلة الخروج المقيسة: `0x25eb4c → 0x25e0dc → 0x2637c0 → 0x2a979c → 0x43cb34
  → 0x2a92d8 (Procedural_Mesh_Catalog::on_asset_loading) → 0x44adfc (Mesh::preload_stage)
  → 0x42458c → exit(-1) من 0x423bbc`  — و`0x423bbc` هو مسار فشل مولّد أسماء البفات
  (`mov w0,#-1; bl exit`) داخل `Device_Context`، أي **فشل إنشاء buffer** قبل بلوغ的理念.

## 2026-11-11 (determinism + crash chain)
- **الحتمية**: بإطفاء hooks المحمّل صار التشغيل حتمياً: ٣٢/٣٣/٣٣ دفعة ثم خروج (٣ مرات).
  بتشغيل الـhooks النتيجة تتفاوت ١٣ ↔ ٦٥٥,٨٠٠ دفعة ⇒ السباق في **توقيت** تركيب الـhooks،
  وليس في المحرك نفسه.
- **سلسلة الانهيار الحتمية**: `0x25e0dc → 0x2637c0 → 0x149414 → 0x43cb34 (async loader)
  → 0x148ddc → 0x44adfc (Mesh::preload_stage) → 0x424440 → 0x434b7c (create_vertex_layout)
  → 0x434eb0 (nv::HashMap<unsigned,Vertex_Declaration_ANDROID*>::findIndex)`
  مع `ldr x19,[x0,#8]` على `this = 0x7ba56c58` غير معيّن ⇒ **مؤشر معلّق** لا null.
- `Device_Context::im_init` **يُنفّذ ويكتمل** (مرة واحدة)، و`eglCreateContext` مرة واحدة فقط ⇒
  المؤشر قديم/مُستبدل، وليس مديراً مفقوداً.

## 2026-11-11 — أول حالة مستقرة طويلة (747k دفعة) + سبب السواد
- **حماية LMK**: `su -c 'echo -1000 > /proc/<pid>/oom_score_adj'` بعد الإقلاع بثوانٍ ⇒ العملية تعيش 120s+
  بلا خروج وبلا انهيار (كانت تُقتل بـ`reason=3 LOW_MEMORY`).
- **الترقيعات الفعّالة الآن** (PATCH_EXTRA): سقف أسماء البفات `0x423b30/0x423b54`,
  سقف أسماء التكستشرات `0x423e10/0x423e34` (كلها `b.hi` → NOP)، و`Sound_Handler::init/play`
  (`0x2bf51c`, `0x2bf90c` → `ret`). النتيجة: ٧٤٧,٤٠٠ دفعة رسم، لا EXIT، لا SIGNAL.
- **حالة المحرك**: `Post Load Init End` + `Warm up streaming data` + `0 unclustered entities`.
- **سبب السواد المثبت نصّاً**: `Init materials:` ثم `error : Unknown material 'default'`
  ⇒ كل شيء يُرسم بلا مادة. لا `glCreateTextures` ولا `glTextureStorage2D` إطلاقاً في هذا التشغيل.
- الأصول: الـOBB فيه `.ogl_shader` (GL) و`.shader_d3d11` (D3D) لكن **لا يوجد أي أصل باسم material/default؛
  المواد تُشتق من الشيدرات** — فالمرشّح التالي: فشل تسجيل مادة `default` من مجموعة الشيدرات المحمّلة.

## 2026-11-11 (evening) — استقرار + اكتشاف d3d11
- **قاتل الذاكرة**: العملية تستخدم 1.34GB RSS + 2.89GB swap فيقتلها lmkd.
  الحل الفعّال: `su -c 'echo -1000 > /proc/<pid>/oom_score_adj'` **فور** ظهور pid
  (+ طاقة Mesa: `MESA_SHADER_CACHE_DISABLE=true`, `MESA_GLSL_CACHE_DISABLE=true`).
  النتيجة: حيّ 110s+، **653,400** دفعة رسم.
- **حزمة الترقيعات الحالية** (PATCH_EXTRA):
  `0x423b30/0x423b54` (سقف أسماء البفات)، `0x423e10/0x423e34` (سقف أسماء التكستشرات) → NOP،
  `0x2bf51c` (Sound_Handler::init) و`0x2bf90c` (play) → ret.
- **سبب السواد (مرشّح قوي)**: المحرك يحمّل `*.shader_d3d11` (5304 مرجعاً) لا `.ogl_shader`
  (2709 ملفاً موجودة في الـOBB). `setShaderListExtension` يُنادى مرة واحدة بقيمة 2 من 0x22a298؛
  تغييرها إلى 1 أو 3 **لم يغيّر** الاختيار ⇒ المفتاح ليس هذا الـenum.
- `All.variables.raw` (7786 بايت نصي) فيه `:/display`: `use_d3d9_ex true`, `vendor_agnostic false`,
  `be_ogl_420_core_compliant false`، و`/render/*: shader_quality 0/1/2`.
  `assets/data/android.variables` يضيف بروفايل `Shield_ATV` (1280x720, shader_quality 2) ولا يمسّ D3D/OGL.
- **التالي**: تجربة تجاوز المتغيرات (نسخة `All.variables.raw` معدّلة في مجلد اللعبة أو داخل الـOBB)
  مع `use_d3d9_ex false` / `be_ogl_420_core_compliant true`، أو إيجاد مولّد لاحقة الشيدر (نتاج
  `".shader_" + ext`) لتحديد القيمة الصحيحة.

## تصحيحان مهمان (بحث 2026-11-11)
- **أسماء `.shader_d3d11` طبيعية**: المحرك يخزّن HLSL ويترجمه إلى GLSL وقت التشغيل (HLSLParser،
  the-witness.net 2014). في الـOBB ثلاث قوائم: `shaders.shader_list.raw`، `shaders.gl_shader_list.raw`،
  `shaders.and_shader_list.raw`. الشيدرات فعلاً تُترجم وتُبنى (compile fails = 0) ⇒ ليس هذا سبب السواد.
- **`Unknown material 'default'` تحذير غير قاتل**: يظهر بنفس الترتيب على الـPC (سجلّات 2016–2018)
  وبعده `Loaded 49491 entities`. المادة `default` ليست أصلاً؛ هي اسم مرجعي في بيانات الكيانات.
- المتبقي الحقيقي: لماذا **لا يُنشأ أي تكستشر** (`glCreateTextures` = 0) مع أن العالم يُحمّل
  (`Post Load Init End`, `Warm up streaming data`). المدخلات (لمس/أزرار/سحب) لا تغيّر شيئاً وYMAX=16.

## 2026-11-11 (أحدث حالة) — خيط التحميل عالق
- الخيوط: `Asset_Loader` موجود لكنه في `futex_wait_queue_me` (كتل على قفل/شرط).
  الخيوط الأخرى: `gl0, gdrv0, zfq0, zcq0..3, zcfq0/1/2/3` (داخلية)، `Sound_Player/Decoder` (معطّلة)،
  `BinkAsy0/1` (فيديو).
- A/B على hooks المحمّل: **مفعّلة** ⇒ يمشي 650k دفعة لكن الخيط عالق ولا تكستشرات.
  **مطفأة** ⇒ يموت عند ~30 دفعة. يعني الـhooks هي ما يمنع القتل المبكر، لكنها لا تحلّ التعليق.
- كل الرسم = `glDrawArrays(count=3)` (مثلث شاشة كاملة) — تمريرة warmup، لا هندسة ولا تكستشرات.
- الحالة المثبتة الآن على الجهاز: APK بـ6 ترقيعات (سقفا البفات/التكستشرات + الصوت)، حماية oom،
  العملية حيّة وتصل #13,000+ دفعة.
- التالي: (أ) معرفة صاحب الـfutex (gdb attach أو تتبّع owner)، أو (ب) تجاوز المحمّل غير المتزامن
  بتحميل متزامن (patch على `Async_Asset_Loader` ليعمل inline).

## 2026-11-11 (سقف الذاكرة)
- قياس RSS أثناء التشغيل: 197MB@5s → 865MB@10s → 1.35GB@15s → 2.16GB@30s → **3.68GB@45s**
  ثم يقتلها lmkd (reason=3 LOW_MEMORY) عند ~14,400 دفعة رسم. المساحة الحرة على الجهاز 4–6GB،
  و`oom_score_adj=-1000` لا يحمي (lmkd يقتل عند thrash).
- **ليس الـOBB**: نفس النمو تقريباً مع `main.60.orig.obb` (2.16GB@30s) مقابل pkgfix (2.51GB@30s).
- المحرك يطبع `OGL: free texture memory = 8440376` (8.4GB) ويحمّل العالم كله بناءً على ذلك.
- محاولة تقييد استعلامات `glGetIntegerv` (NVX/ATI memory info) **لم تُنادَ إطلاقاً** ⇒ الرقم مصدره
  مكان آخر (مرشّح قوي: ستاب `libnvsi.so` الذي يرجّع 0 فيكل شيء، فيسقط المحرك على قيمة افتراضية ضخمة).
- التالي: (أ) إرجاع قيمة ذاكرة واقعية من `nvsi*`، (ب) أو البحث عن مصدر `free texture memory` في الباينري،
  (ج) أو تجاوز المحمّل غير المتزامن (الخيط عالق على futex).

## 2026-11-11 (حلّ انفجار الذاكرة) ✅
- **السبب المثبت:** `Device::init_extensions` (vaddr `0x4253c0`) يستدعي
  `glGetIntegerv(0x87FB / 0x87FC / 0x87FD)` (ATI free VBO/texture/renderbuffer memory)
  ويطبع النتيجة في `0x427bd8 / 0x427c04 / 0x427c2c`، ثم يبني ميزانية التخزين المؤقت عليها.
  على الجوال رجعت **8,440,376 KB (8.4GB)** فحمّل العالم كله.
- **الترقيع:** في `glGetIntegerv` wrapper (`libGLESvX.so`) قيّدنا القيم الأربع لكل من
  `0x87FB/0x87FC/0x87FD/0x87FE/0x9047/0x9048/0x9049` إلى **1,500,000 KB** مع تسجيل أول 6 استدعاءات.
- **النتيجة المقيسة:**
  | | قبل | بعد |
  |---|---|---|
  | reported free texture memory | 8,440,376 | **1,500,000** |
  | RSS @45s | 3.68 GB (متزايد) | **1.21 GB (ثابت)** |
  | العمر | يقتلها lmkd عند ~45s | **حيّ > 45s** |
- **ملاحظة Ghidra:** عناوين Ghidra = vaddr + 0x100000. الإشارة التي ظهرت عند `0x527c18`
  هي في الحقيقة `0x427c18`؛ و`Device::init_extensions` = `0x4253c0` لا `0x5253c0`.
- **ما زال:** `Asset_Loader` على `futex_wait_queue_me`، الشاشة موحّدة (YAVG=YMAX=16)، لا تكستشرات.

## 2026-11-11 (OBB + نقطة الانسداد الحقيقية)
- **OBB نظيف بلا تكرار:** `build_clean_obb.py` → 186 حزمة (5 أصلية + 181 مبنية)، 241 فهرس،
  صفر تكرار (تحقق مستقل: 35,901 عضو حزمة، ولا واحد مسطّح)، وأخطاء `opening bundle file` من 72 → 3.
- **لاحظ الفرق:** مع الحزم المبنية: 73,843 فشل أصل / 34,783 «Creating»؛ مع الأصلي: 34,591 / 30,691.
  أي أن الحزم تعمل، لكنها لا تحلّ الفشل.
- **الانسداد الحقيقي:** حتى **التكستشرات المدمجة** تفشل:
  `white / black / default / default-normal / default-blend / default_lightmap : error : texture asset failed to load.`
  وهذه موجودة فعلياً كملفات مسطّحة (`white.texture`, `default.texture`) وداخل `globals_0.pkg`.
  ⇒ الفشل في **قراءة/فكّ** الأصل لا في إيجاده، ويحدث **قبل** أي نداء GL (`glCreateTextures` = 0).
- **الفرضية الأقوى:** نسخة SHIELD تعتمد مرحلة «processed assets» (لاحظ الرمز
  `Asset_Loader::save_unbundled_processed_assets_list`) تُنزَّل من CDN نفيديا الميت — بدونها كل تكستشر يفشل.
- **الذاكرة محلولة:** تقييد `glGetIntegerv(0x87FB/FC/FD)` إلى 1.5GB + zram 8GB + `oom_score_adj=-1000`
  ⇒ حيّ ودائم، RSS ~1.2GB.

## 2026-11-11 (اكتشاف المجلد اليتيم)
- **السبب الجذري لفشل كل الأصول:** مجلد `/sdcard/Android/data/<pkg>/files/data-android/` كان موجوداً
  وفيه ملف واحد يتيم (`save_58377_0.pkg`). المحرك **يفضّل المجلد على الـOBB** (نفس سلوك `data-pc/`
  في نسخة PC) — فقرأ من مجلد ناقص وفشل كل شيء.
- بعد نقله إلى `/data/local/tmp/data-android.bak`: الفشل 32,285 → **10,071**، و`glGenTextures` 0 → **1**.
- **S3TC ليس السبب:** سلسلة الامتدادات تُظهر `s3tc=1` (مقاسة داخل طبقتنا، مكتوبة في `files/ext.txt`).
- `Texture_Map::load` هوك مركّب ويعمل لكن **صفر نداءات** ⇒ الفشل قبلها (طبقة Asset_Loader).
- **أفضل تركيبة حتى الآن:** OBB أصلي + بلا `data-android` = 10,071 فشل / 9,208 كائن.
  مع OBB الحزم المبنية: 29,953 فشل — أسوأ.
- المتبقي: تكستشرات مواد بأسماء عامة (`alpha`, `blend`, `normal`, `diffuse`) غير موجودة كملفات
  `.texture` مسطّحة — تُحلّ عبر مواد/حزم، وسبب فشلها لم يُحدد بعد.

## 2026-11-12 (تشخيص البيئة + OBB)
- **الـOBB ليس ناقصاً:** كل المرايا (apkaward/archive.org/pdalife) تحمل **نفس** الملف
  (main 1,317,348,233 + patch 878,750,471). «1.9GB» كان حجم الـzip لا الـOBB.
  `filelist.txt.raw` مشترك مع نسخة PC ويعدّد 24k ملف `shader_d3d11` لم تُشحن لأندرويد.
- **الحزم الخمس الأصلية بلا فهارس** (`globals_0/shaders_0/save_common_0,1/save_shared_0`)
  بينما 215 حزمة مستوى **لها** فهارس وبلا حزم. إزالة الحزم الخمس (nopkg) = صفر تكرار
  لكن المحرك يتوقف عند 5.18s و29 خطأ فتح حزمة ⇒ **الحزم الخمس لازمة**.
- **سببان بيئيان انكشفا هذي الجولة:**
  1. الجهاز كان **نائماً/مقفولاً** (`mWakefulness=Dozing`, focus=NotificationShade) ⇒ المحرك
     ينتظر بلا نهاية. بعد التنبيه + التركيز: الكائنات 2,047 → **40,921**.
  2. ملفات يتيمة: `files/profile.txt` = "low"، ومجلد `save/` فارغ، ومجلد `data-android/`
     (سبق). حُذفت كلها.
- **ملاحظة منهجية:** أرقام الفشل الإجمالية غير قابلة للمقارنة بين التشغيلات (تتناسب مع مدة
  بقاء العملية). المقياس الصحيح = أصول فريدة مفقودة.
- **الهوكات المضافة:** `Texture_Map::load` (لا يُنادى أبداً — الفشل قبله)،
  `Asset_Loader::asset_exists` (مركّب، لم يُنادَ في التشغيلات المتوقفة)،
  `Async_Asset_Loader::{add_query,start_thread,process_finished_queries}` (صفر نداءات).
- **الحالة:** التوقف غير حتمي — أحياناً 40k كائن ثم `Warm up streaming`، وأحياناً 1,692 سطراً
  وتوقف مبكر. الشاشة سوداء في الحالتين، وصفر تكستشرات (سوى 1).
