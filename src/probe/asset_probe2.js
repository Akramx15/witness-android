/* witness-asset-probe v2: Frida 17 -> instance method, wait for module load */
const M = 'libwitness_android64F.so';
const counts = {};
const names = [];
let installed = false;
function note(tag, n, extra) {
  counts[tag] = (counts[tag] || 0) + 1;
  if (names.length < 80) names.push(tag + ' ' + n + (extra === undefined ? '' : ' ' + extra));
}
function hook(m, name, tag, fn) {
  try {
    const a = m.getExportByName(name);
    if (!a) { console.log('HOOK MISS ' + tag); return; }
    Interceptor.attach(a, { onEnter: fn });
    console.log('hooked ' + tag + ' @ ' + a);
  } catch (e) { console.log('HOOK FAIL ' + tag + ' ' + e.message); }
}
function install(m) {
  if (installed) return; installed = true;
  console.log('installing on ' + m.name + ' base=' + m.base);
  hook(m, '_Z10asset_loadPKcPib', 'asset_load2', function (args) {
    try { note('load', args[0].readCString(), args[1].isNull() ? -1 : args[1].readInt()); } catch (e) {}
  });
  hook(m, '_Z10asset_loadPKcS0_Pib', 'asset_load4', function (args) {
    try { note('load4', args[0].readCString()); } catch (e) {}
  });
  hook(m, '_ZN19Texture_Map_ANDROID8tex_loadEPKv', 'tex_load', function () { note('TEX_LOAD', ''); });
  hook(m, '_Z22create_device_materialv', 'dev_mat', function () { note('CREATE_DEVICE_MATERIAL', ''); });
  hook(m, '_ZN12Asset_Loader23getAssetBundleAndOffsetEPKcRN2nv6StringERlPl', 'bundle', function (args) {
    try { note('BUNDLE', args[0].readCString()); } catch (e) {}
  });
}
function tryInstall() {
  try { install(Process.getModuleByName(M)); } catch (e) {}
}
if (Process.attachModuleObserver) {
  Process.attachModuleObserver({ onAdded: function (mod) { if (mod.name === M) install(mod); } });
}
tryInstall();
setInterval(tryInstall, 100);

setTimeout(function () {
  console.log('=== COUNTS ' + JSON.stringify(counts));
  names.forEach(function (l) { console.log('  ' + l); });
  console.log('=== END');
}, 25000);
