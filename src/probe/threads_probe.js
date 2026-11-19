/*
 * threads_probe.js — E2: do the loader/streaming workers ever get created and
 * ever run? Counts pthread_create by caller and samples thread count.
 * Pair with the no-code sampler:  for t in /proc/$PID/task/*; do cat $t/comm; done | sort | uniq -c
 */
const libc = Process.getModuleByName('libc.so');
let n = 0;
const callers = {};
try {
  const pc = libc.getExportByName('pthread_create');
  Interceptor.attach(pc, {
    onEnter: function () {
      n++;
      let s = '?';
      try { s = DebugSymbol.fromAddress(this.returnAddress).toString(); } catch (e) {}
      callers[s] = (callers[s] || 0) + 1;
      if (n <= 40) console.log('pthread_create #' + n + ' <- ' + s);
    }
  });
  console.log('hooked pthread_create @ ' + pc);
} catch (e) {
  console.log('pthread_create hook failed: ' + e.message);
}

setInterval(function () {
  console.log('threads=' + Process.enumerateThreads().length + ' creates=' + n +
              ' ' + JSON.stringify(callers));
}, 3000);
