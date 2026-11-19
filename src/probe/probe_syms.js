var m = Process.getModuleByName('libwitness_android64F.so');
console.log('OK base=' + m.base + ' size=' + m.size);
var names = ['_Z10asset_loadPKcS0_Pib','_Z10asset_loadPKcPib',
             '_ZN12Asset_Loader23getAssetBundleAndOffsetEPKcRN2nv6StringERlPl',
             '_ZN19Texture_Map_ANDROID8tex_loadEPKv',
             '_Z22create_device_materialv',
             '_ZN2nv10ThreadPool3runEPFvPviES1_'];
names.forEach(function (n) {
  try { console.log(n + ' -> ' + Module.getExportByName('libwitness_android64F.so', n)); }
  catch (e) { console.log(n + ' -> MISSING'); }
});
console.log('threads=' + Process.enumerateThreads().length);
