var all = Process.enumerateModules().filter(function(m){ return /witness|GLESvX|EGX/i.test(m.name); });
all.forEach(function(m){ console.log(m.name+' base='+m.base+' size='+m.size+' path='+m.path); });
console.log('total modules='+Process.enumerateModules().length);
var r = Process.getModuleByName('libwitness_android64F.so');
console.log('ranges:');
Process.enumerateRanges({protection:'r-x', coalesce:true}).forEach(function(x){
  if (x.base.compare(r.base) >= 0 && x.base.compare(r.base.add(r.size)) < 0) console.log('  '+x.base+' '+x.size+' '+x.protection);
});
