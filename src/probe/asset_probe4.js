/*
 * asset_probe4.js — corrected hook set (asset_probe3's asset_load was never called).
 * Attach while the process is parked in the launch gate, then delete .../files/GATE.
 */
const M = 'libwitness_android64F.so';
const OUT = '/storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/frida_assets4.log';
const m = Process.getModuleByName(M);
const counts = { load: 0, bundle: 0, add_bundle: 0, tex_load_asset: 0, tex_loaded: 0, tex_loaded_fail: 0, start_thread: 0 };
let lines = 0;
let f = null; try { f = new File(OUT, 'w'); } catch (e) {}
function out(s) { if (lines++ < 3000) { console.log(s); try { if (f) f.write(s + '\n'); } catch (e) {} } }
function hook(name, tag, onEnter, onLeave) {
  let a = null;
  try { a = m.getExportByName(name); } catch (e) {}
  if (!a) { out('# MISS ' + tag); return; }
  Interceptor.attach(a, { onEnter: onEnter, onLeave: onLeave });
  out('# hooked ' + tag + ' @ +0x' + a.sub(m.base).toString(16));
}
out('# base=' + m.base);

/* void Asset_Loader::load_asset(Asset_Type, const char*, uint, long, Asset*) */
hook('_ZN12Asset_Loader10load_assetE10Asset_TypePKcjlP5Asset', 'load_asset',
  function (args) {
    counts.load++;
    this.t = -1; this.n = '?';
    try { this.t = args[0].toInt32(); } catch (e) {}
    try { this.n = args[1].readCString(); } catch (e) {}
    if (counts.load <= 400 || counts.load % 200 === 0) out('LOAD type=' + this.t + ' ' + this.n);
  });

/* bool Asset_Loader::getAssetBundleAndOffset(const char*, nv::String&, long&, long*) */
hook('_ZN12Asset_Loader23getAssetBundleAndOffsetEPKcRN2nv6StringERlPl', 'get_bundle', function (args) {
  counts.bundle++;
  this.n = '?';
  try { this.n = args[0].readCString(); } catch (e) {}
  if (counts.bundle <= 200) out('BUNDLE? ' + this.n);
}, function (ret) {
  if (!(ret.toInt32() & 0xff)) out('BUNDLE=NO ' + this.n);
});

/* void Asset_Loader::add_bundle(const char*, const char*, Bundle_Cache_Mode) */
hook('_ZN12Asset_Loader10add_bundleEPKcS1_NS_17Bundle_Cache_ModeE', 'add_bundle', function (args) {
  counts.add_bundle++;
  let a = '?', b = '?';
  try { a = args[0].readCString(); } catch (e) {}
  try { b = args[1].readCString(); } catch (e) {}
  out('ADD_BUNDLE ' + a + ' <- ' + b);
});

/* void Texture_Catalog::load_asset(Async_Asset_Loader::Query_Data*) */
hook('_ZN15Texture_Catalog10load_assetEPN18Async_Asset_Loader10Query_DataE', 'tex_cat_load', function () {
  counts.tex_load_asset++;
  if (counts.tex_load_asset <= 50) out('TEXCAT load_asset #' + counts.tex_load_asset);
});

/* void Texture_Catalog::on_asset_loaded(Query_Data*, bool) */
hook('_ZN15Texture_Catalog15on_asset_loadedEPN18Async_Asset_Loader10Query_DataEb', 'tex_cat_loaded', function (args) {
  let ok = 0; try { ok = args[1].toInt32() & 0xff; } catch (e) {}
  if (ok) counts.tex_loaded++; else counts.tex_loaded_fail++;
  if (counts.tex_loaded + counts.tex_loaded_fail <= 50) out('TEXCAT loaded ok=' + ok);
});

/* void Async_Asset_Loader::start_thread() */
hook('_ZN18Async_Asset_Loader12start_threadEv', 'start_thread', function () {
  counts.start_thread++;
  out('START_THREAD #' + counts.start_thread);
});

out('READY');
