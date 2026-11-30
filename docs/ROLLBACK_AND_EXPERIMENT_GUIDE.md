# Experiment, Build Ledger & Rollback Guide / دليل التجارب والرجوع للخلف

دليل عملي (عربي + English) لإدارة التجارب والأعطال في `witness-android` بحيث يمكنك تجربة أي تعديل في الشيم أو الشيدرات أو الباينري مع إمكانية الرجوع الآمن خلال ثوانٍ.

---

## 1. Golden Rules / القواعد الذهبية

1. **فرع لكل تجربة (`Branch per Experiment`):** لا تجرّب تغييرات غير مؤكدة مباشرة على `main`؛ افتح فرع `exp/<name>`.
2. **وسم لكل نسخة ناجحة (`Tag per Good Build`):** بعد كل بناء يمر بالتشغيل والقياس بدون تراجع، ضع عليه `git tag`.
3. **لا ترفع أو تلتزم بالملفات الثقيلة أو المفاتيح:** مجلدات `prebuilt/` و`build-shim/` و`out/` وملفات `*.apk` و`*.so` و`*.keystore` مستبعدة عبر `.gitignore`.
4. **اختبر متغيرات البيئة قبل تعديل C:** معظم خصائص `w221` تُضبط فوراً عبر `loop_env.txt` بدون إعادة بناء APK.

---

## 2. Standard Tags / الوسوم المعتمدة

| Tag | Meaning / المعنى |
|---|---|
| `v0.1-pre-consolidation` | خط الأساس قبل الدمج (`3d134ae`, بنية `w127/w128`) |
| `v1.0-w221-consolidated` | الدمج الكامل والموثّق لنسخة `w221` (`78.72 FPS` avg) مع بايبلاين محمول |
| `v2.0-audio-ok` *(planned)* | عند إكمال المرحلة 2 (إعادة صوت OpenSL ES) |

---

## 3. Experiment & Build Workflow / دورة العمل القياسية

### Step A — Start an Experiment Branch / بدء فرع تجربة
```bash
bash scripts/rollback.sh new-exp phase2-opensl-audio
# equivalent: git checkout -b exp/phase2-opensl-audio
```

### Step B — Build, Pack, Sign & Test / البناء والتوقيع والاختبار
```bash
# 1. Verify prebuilts (Mesa 25.0.7, Turnip v27.0.0, FCL, libc++_shared.so)
python scripts/fetch_prebuilts.py --status

# 2. Full compile + pack + sign + adb install + triage (or add --build-only)
bash src/cycle.sh w222 60

# Fast C-only incremental update onto an existing w221 APK:
python src/repack_w221.py --base out/w221-signed.apk --out out/w222-signed.apk \
  lib/arm64-v8a/libEGX.so=build-shim/libEGX.so
```

### Step C — Record Metrics into Ledger & CHANGELOG / تسجيل النتائج
```bash
python scripts/record_build.py \
  --tag w222 \
  --apk out/w222-signed.apk \
  --log out/w222.log \
  --env WITNESS_DISP_PCT=60 \
  --env WITNESS_RES_PCT=67 \
  --notes "OpenSL audio queue test"
```
يضيف هذا الأمر السطر تلقائياً إلى `plans/build_ledger.jsonl` ويحدّث قسم `Recorded Builds` في `CHANGELOG.md`.

### Step D — Tag Good Builds / توثيق النسخة الناجحة
```bash
git add -A && git commit -m "phase2: restore OpenSL buffer queue"
bash scripts/rollback.sh tag-good v2.0-audio-ok "OpenSL audio working at 75+ FPS"
```

---

## 4. Rollback Procedures / طرق الرجوع عند حدوث مشكلة

### 4.1 Undo One Bad Commit Safely (`git revert`) / التراجع عن Commit معيّن
الأفضل على `main` لأنه يحفظ التاريخ ولا يعيد كتابته:
```bash
bash scripts/rollback.sh list
bash scripts/rollback.sh revert <commit-hash>
```

### 4.2 Jump Back to a Known Good Tag (`git checkout` / recovery branch) / الرجوع إلى Tag سليم
لإنشاء فرع إنقاذ جديد من `v1.0-w221-consolidated` أو `v0.1-pre-consolidation` بدون فقدان أي شغل حالي:
```bash
bash scripts/rollback.sh to-tag v1.0-w221-consolidated
# or directly inspect:
git checkout v0.1-pre-consolidation -- src/egl_mesa_shim.c
```

### 4.3 Find Which Commit Broke FPS or Visuals (`git bisect`) / صيد سبب التراجع تلقائياً
```bash
git bisect start
git bisect bad HEAD
git bisect good v1.0-w221-consolidated

# At each midpoint commit:
bash src/cycle.sh bisect-test 45
# Inspect out/bisect-test.log via src/triage.sh, then mark:
git bisect good   # if FPS/visuals are OK
git bisect bad    # if bug/regression reproduces

# When finished:
git bisect reset
```
يمكنك عرض هذا الملخص في أي وقت عبر `bash scripts/rollback.sh bisect-help`.

---

## 5. Device-Side Quick Rollback / التراجع السريع على الهاتف

كثير من المشاكل (شاشة سوداء، تقطيع، خيط عالق، اختفاء أشجار) سببها متغيرات `loop_env.txt` أو بقايا مجلدات على الهاتف، وليس الكود نفسه:

1. **مسح ملفات التشغيل المؤقتة على الهاتف فوراً (`loop_env.txt`، `GATE`، `exit_ignore`، `data-android/`):**
   ```bash
   bash scripts/rollback.sh device-env reset
   ```
   *(تحذير: وجود مجلد `files/data-android/` يجعل المحرك يتجاهل الـ OBB ويسبب آلاف أخطاء الأصول!)*

2. **تجربة فرض إعدادات آمنة بدون إعادة بناء APK:**
   أنشئ ملفاً نصياً، مثل `safe_env.txt`:
   ```ini
   WITNESS_DEBUG=0
   WITNESS_QUERY_MODE=0
   WITNESS_SGSR=1
   WITNESS_UBO_RING=1
   WITNESS_FIX_STIPPLE=1
   WITNESS_BUNDLE_FIX=1
   ZINK_DESCRIPTORS=compact
   ZINK_DEBUG=optimal_keys,gpl,noreorder
   GALLIUM_THREAD=1
   ```
   ثم ادفعه بالسكربت:
   ```bash
   bash scripts/rollback.sh device-env push safe_env.txt
   ```

3. **إعادة تثبيت نسخة APK سابقة مع الاحتفاظ بملفات الحفظ (`-r -d`):**
   ```bash
   adb install -r -d --bypass-low-target-sdk-block out/w221-signed.apk
   ```
   *(ملاحظة: لا تستخدم `adb uninstall` إلا إذا أردت مسح الحفظ أو العودة إلى APK الأصلي غير الموقّع بمفتاح `witnesstest`.)*

4. **استعادة الـ OBB الأصلي إذا جرى تعديله:**
   استبدل `main.60.com.nvidia.thekla.witness.obb` بالنسخة الأصلية المحفوظة (`sha256: 7e38b923...`).
