/* witness-asset-probe: which assets does the engine actually request? */
const M = 'libwitness_android64F.so';
const counts = {};
const names = [];
function note(tag, n, extra) {
  counts[tag] = (counts[tag] || 0) + 1;
  if (names.length < 80) names.push(tag + ' ' + n + (extra === undefined ? '' : ' ' + extra));
}
function hook(name, tag, fn) {
  try {
    const a = Module.getExportByName(M, name);
    Interceptor.attach(a, { onEnter: fn });
    console.log('hooked ' + tag + ' @ ' + a);
  } catch (e) { console.log('HOOK FAIL ' + tag + ' ' + e.message); }
}
hook('_Z10asset_loadPKcPib', 'asset_load2', function (args) {
  try {
    const n = args[0].readCString();
    const sz = args[1].isNull() ? -1 : args[1].readInt();
    note('load', n, sz);
  } catch (e) {}
});
hook('_Z10asset_loadPKcS0_Pib', 'asset_load4', function (args) {
  try { note('load4', args[0].readCString()); } catch (e) {}
});
hook('_ZN19Texture_Map_ANDROID8tex_loadEPKv', 'tex_load', function () { note('TEX_LOAD', ''); });
hook('_Z22create_device_materialv', 'dev_mat', function () { note('CREATE_DEVICE_MATERIAL', ''); });
hook('_ZN12Asset_Loader23getAssetBundleAndOffsetEPKcRN2nv6StringERlPl', 'bundle', function (args) {
  try { note('BUNDLE', args[0].readCString()); } catch (e) {}
});

setTimeout(function () {
  let ext = {};
  names.forEach(function (l) {
    const p = l.split(' ');
    const nm = p[1] || '';
    const e = nm.indexOf('.') >= 0 ? nm.split('.').pop().toLowerCase() : '(none)';
    ext[e] = (ext[e] || 0) + 1;
  });
  console.log('=== COUNTS ' + JSON.stringify(counts));
  console.log('=== FIRST ASSETS');
  names.forEach(function (l) { console.log('  ' + l); });
  console.log('=== END');
}, 25000);
