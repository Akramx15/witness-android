/*
 * asset_probe5.js — control + layer discrimination.
 * Controls prove Interceptor is live in libwitness; the rest shows which
 * per-catalog loaders run during a full init.
 */
const M = 'libwitness_android64F.so';
const OUT = '/storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/frida_assets5.log';
const m = Process.getModuleByName(M);
const c = {};
let lines = 0, f = null;
try { f = new File(OUT, 'w'); } catch (e) {}
function out(s) { if (lines++ < 600) { console.log(s); try { if (f) f.write(s + '\n'); } catch (e) {} } }
function hook(name, tag, onEnter) {
  let a = null;
  try { a = m.getExportByName(name); } catch (e) {}
  if (!a) { out('# MISS ' + tag); return; }
  Interceptor.attach(a, { onEnter: onEnter || function () { c[tag] = (c[tag] || 0) + 1; } });
  out('# hooked ' + tag + ' @ +0x' + a.sub(m.base).toString(16));
}
out('# base=' + m.base);

/* controls: must fire during init */
hook('_ZN2nv10ThreadPool3runEPFvPviES1_', 'CTRL_ThreadPool_run');
hook('_ZN12File_Manager4openEPKc', 'CTRL_FileManager_open', function (args) {
  c.CTRL_FileManager_open = (c.CTRL_FileManager_open || 0) + 1;
  if (c.CTRL_FileManager_open <= 12) { let s = '?'; try { s = args[0].readCString(); } catch (e) {} out('FILE open ' + s); }
});

/* per-catalog loaders */
hook('_ZN21Lightmap_Page_Catalog10load_assetEPN18Async_Asset_Loader10Query_DataE', 'Lightmap_load');
hook('_ZN15Texture_Catalog10load_assetEPN18Async_Asset_Loader10Query_DataE', 'Texture_load');
hook('_ZN15Texture_Catalog16on_asset_loadingEPN18Async_Asset_Loader10Query_DataERNS0_14Callback_StateE', 'Texture_on_loading');
hook('_ZN12Mesh_Catalog10load_assetEPN18Async_Asset_Loader10Query_DataE', 'Mesh_load');
hook('_Z22create_device_materialv', 'create_device_material');
hook('_ZN23Render_Material_Catalog20load_given_full_nameEPKcS1_lP15Render_Materialb', 'Mat_load_name', function (args) {
  c.Mat_load_name = (c.Mat_load_name || 0) + 1;
  let s = '?'; try { s = args[0].readCString(); } catch (e) {}
  if (c.Mat_load_name <= 30) out('MATERIAL ' + s);
});

/* driven by calls, not timers */
hook('_ZN12Asset_Loader10load_assetE10Asset_TypePKcjlP5Asset', 'AL_load_asset', function (args) {
  c.AL_load_asset = (c.AL_load_asset || 0) + 1;
  let s = '?', t = -1;
  try { s = args[1].readCString(); } catch (e) {}
  try { t = args[0].toInt32(); } catch (e) {}
  if (c.AL_load_asset <= 20) out('AL_LOAD type=' + t + ' ' + s);
});

out('READY');
