/*
 * asset_probe3.js — The Witness / zink black frame, experiment E1.
 *
 * Attach to the gated process (see PLAN-blackframe-next.md, step 1), let the
 * script print "READY", then delete .../files/GATE to release the engine.
 *
 * All addresses are resolved by symbol name, so this survives a re-signed APK.
 * Output: console + /storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/frida_assets.log
 */
const M = 'libwitness_android64F.so';
const OUT = '/storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/frida_assets.log';

const counts = { load: 0, load_fail: 0, exists: 0, exists_false: 0, tex_load: 0, dev_mat: 0, zip: 0 };
let lines = 0, cap = 4000;

let f = null;
try { f = new File(OUT, 'w'); } catch (e) {}
function out(s) {
  if (lines++ < cap) { console.log(s); try { if (f) f.write(s + '\n'); } catch (e) {} }
}
function mod() {
  try { return Process.getModuleByName(M); } catch (e) { return null; }
}
const m = mod();
if (!m) { console.log('FATAL: ' + M + ' not mapped'); }
else {
  out('# base=' + m.base + ' size=' + m.size);
  function hook(name, tag, onEnter, onLeave) {
    let a = null;
    try { a = m.getExportByName(name); } catch (e) {}
    if (!a) { out('# MISS ' + tag + ' (' + name + ')'); return; }
    Interceptor.attach(a, { onEnter: onEnter, onLeave: onLeave });
    out('# hooked ' + tag + ' @ ' + a + ' (off +0x' + a.sub(m.base).toString(16) + ')');
  }

  /* bool asset_load(const char* name, const char* filename, int* size, bool quiet) */
  hook('_Z10asset_loadPKcS0_Pib', 'asset_load',
    function (args) {
      counts.load++;
      this.n = '?'; this.sz = args[2];
      try { this.n = args[0].readCString(); } catch (e) {}
      if (counts.load <= 600 || counts.load % 500 === 0) out('LOAD ' + this.n);
    },
    function (ret) {
      let sz = -1;
      try { if (this.sz && !this.sz.isNull()) sz = this.sz.readInt(); } catch (e) {}
      if (!(ret.toInt32() & 0xff)) { counts.load_fail++; out('FAIL ' + this.n + ' -> ret=0'); }
      else if (counts.load % 997 === 0) out('  ok ' + this.n + ' size=' + sz);
    });

  /* bool Asset_Loader::asset_exists(const char* name, bool) */
  hook('_ZN12Asset_Loader12asset_existsEPKcb', 'asset_exists',
    function (args) {
      counts.exists++;
      this.n = '?';
      try { this.n = args[0].readCString(); } catch (e) {}
      if (counts.exists <= 300) out('EXISTS? ' + this.n);
    },
    function (ret) {
      if (!(ret.toInt32() & 0xff)) { counts.exists_false++; out('EXISTS=NO ' + this.n); }
    });

  /* void Texture_Map_ANDROID::tex_load(const void* pixels) — the upload entry */
  hook('_ZN19Texture_Map_ANDROID8tex_loadEPKv', 'tex_load',
    function () { counts.tex_load++; if (counts.tex_load <= 30) out('TEX_LOAD #' + counts.tex_load); });

  /* Device_Material* create_device_material() */
  hook('_Z22create_device_materialv', 'create_device_material',
    function () { counts.dev_mat++; if (counts.dev_mat <= 30) out('CREATE_DEVICE_MATERIAL #' + counts.dev_mat); });

  /* archive opens: ZipFile::init_standard / init_cached / init_file_mapping */
  ['_ZN7ZipFile13init_standardEPKc', '_ZN7ZipFile11init_cachedEPKc', '_ZN7ZipFile17init_file_mappingEPKc']
    .forEach(function (sym) {
      hook(sym, sym.split(':')[0], function (args) {
        counts.zip++;
        try { out('ZIP ' + args[0].readCString()); } catch (e) {}
      });
    });

  setInterval(function () {
    out('# tick ' + JSON.stringify(counts) + ' threads=' + Process.enumerateThreads().length);
  }, 5000);

  out('READY');
}
