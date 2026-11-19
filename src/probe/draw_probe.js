/*
 * draw_probe.js — E3: which engine path actually draws, and does any texture
 * object ever get created? GL goes through our own shim (libGLESvX.so), so this
 * hooks the shim and resolves each caller's return address back into
 * libwitness_android64F.so (13 378 exported symbols, so names come out readable).
 */
const GL = 'libGLESvX.so';
const g = Process.getModuleByName(GL);
console.log('shim base=' + g.base);

function hook(name, onEnter) {
  let a = null;
  try { a = g.getExportByName(name); } catch (e) {}
  if (!a) { console.log('MISS ' + name); return; }
  Interceptor.attach(a, { onEnter: onEnter });
  console.log('hooked ' + name + ' @ ' + a);
}

const draws = {};
['glDrawElements', 'glDrawArrays', 'glDrawElementsInstanced', 'glDrawArraysInstanced'].forEach(function (n) {
  let c = 0;
  hook(n, function () {
    draws[n] = (draws[n] || 0) + 1;
    if (++c <= 6) {
      let sym = '?';
      try { sym = DebugSymbol.fromAddress(this.returnAddress).toString(); } catch (e) {}
      console.log('DRAW ' + n + ' <- ' + sym);
    }
  });
});

/* canary: if any of these fires, "zero textures" is no longer true */
['glGenTextures', 'glCreateTextures', 'glTexImage2D', 'glTexStorage2D',
 'glCompressedTexImage2D', 'glBindTexture', 'glBindTextureUnit'].forEach(function (n) {
  let c = 0;
  hook(n, function () {
    if (++c <= 4) {
      let sym = '?';
      try { sym = DebugSymbol.fromAddress(this.returnAddress).toString(); } catch (e) {}
      console.log('CANARY ' + n + ' #' + c + ' <- ' + sym);
    }
    if (c === 5) console.log('CANARY ' + n + ' keeps firing (suppressing)');
  });
});

setInterval(function () { console.log('draws=' + JSON.stringify(draws)); }, 5000);
