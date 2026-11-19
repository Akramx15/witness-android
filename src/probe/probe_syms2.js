var m = Process.getModuleByName('libwitness_android64F.so');
console.log('base=' + m.base + ' size=' + m.size + ' name=' + m.name);
var ex;
try { ex = m.enumerateExports(); console.log('exports=' + ex.length); }
catch (e) { console.log('enumerateExports failed: ' + e.message); }
if (ex) {
  var hit = ex.filter(function (e) { return e.name.indexOf('asset_load') >= 0 || e.name.indexOf('Asset_Loader') >= 0; });
  console.log('matching=' + hit.length);
  hit.slice(0, 8).forEach(function (e) { console.log('  ' + e.type + ' ' + e.name + ' @ ' + e.address); });
  console.log('sample: ' + ex.slice(0, 5).map(function (e) { return e.name; }).join(', '));
}
try { console.log('direct -> ' + m.getExportByName('_Z10asset_loadPKcPib')); } catch (e) { console.log('direct err: ' + e.message); }
try { console.log('nullmod -> ' + Module.getExportByName(null, '_Z10asset_loadPKcPib')); } catch (e) { console.log('nullmod err: ' + e.message); }
