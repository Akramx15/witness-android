// Witness SHIELD build — EGL/GL probe. Logs what the engine asks the driver for.
const EGL_NONE = 0x3038;
function attrs(p) {
  if (p.isNull()) return 'NULL';
  const out = [];
  for (let i = 0; i < 64; i++) {
    const k = p.add(i * 8).readS32();
    const v = p.add(i * 8 + 4).readS32();
    if (k === EGL_NONE) { out.push('EGL_NONE'); break; }
    out.push(k.toString(16) + '=' + v);
  }
  return out.join(',');
}
const APIs = { 0x30a0: 'EGL_OPENGL_ES_API', 0x30a2: 'EGL_OPENGL_API', 0x30a1: 'EGL_OPENVG_API' };

function hook(name, mod) {
  let addr = null;
  try { addr = Module.getExportByName(mod, name); } catch (e) { addr = null; }
  if (!addr) { try { addr = Module.getExportByName(null, name); } catch (e) { addr = null; } }
  if (!addr) { console.log('[WIT] missing export ' + name); return; }
  console.log('[WIT] hooked ' + name);
  return addr;
}

const bindAPI = hook('eglBindAPI');
if (bindAPI) Interceptor.attach(bindAPI, {
  onEnter(a) { this.api = a[0].toInt32(); },
  onLeave(r) { console.log('[WIT] eglBindAPI(' + (APIs[this.api] || '0x' + this.api.toString(16)) + ') -> ' + r); }
});

const chooseCfg = hook('eglChooseConfig');
if (chooseCfg) Interceptor.attach(chooseCfg, {
  onEnter(a) { this.attribs = attrs(a[3]); this.n = a[4].toInt32(); },
  onLeave(r) { console.log('[WIT] eglChooseConfig(n=' + this.n + ') attribs{' + this.attribs + '} -> ' + r); }
});

const createCtx = hook('eglCreateContext');
if (createCtx) Interceptor.attach(createCtx, {
  onEnter(a) { console.log('[WIT] eglCreateContext attribs{' + attrs(a[3]) + '} share=' + a[2]); },
  onLeave(r) { console.log('[WIT] eglCreateContext -> ' + r); }
});

const createSurf = hook('eglCreateWindowSurface');
if (createSurf) Interceptor.attach(createSurf, {
  onEnter(a) { console.log('[WIT] eglCreateWindowSurface attribs{' + attrs(a[3]) + '}'); },
  onLeave(r) { console.log('[WIT] eglCreateWindowSurface -> ' + r); }
});

const makeCurrent = hook('eglMakeCurrent');
if (makeCurrent) Interceptor.attach(makeCurrent, {
  onLeave(r) { console.log('[WIT] eglMakeCurrent -> ' + r); }
});

const gpa = hook('eglGetProcAddress');
let seen = {};
if (gpa) Interceptor.attach(gpa, {
  onEnter(a) { const s = a[0].readCString(); this.name = s; },
  onLeave(r) {
    const n = this.name || '?';
    if (/NV_|nv[0-9A-Z]|glGetString|glCreate|glBind/.test(n)) {
      console.log('[WIT] eglGetProcAddress(' + n + ') -> ' + r);
    }
  }
});

// GL strings, once a context is current
['libGLESv3.so', 'libGLESv2.so'].forEach(function (m) {
  let a = null;
  try { a = Module.getExportByName(m, 'glGetString'); } catch (e) { return; }
  Interceptor.attach(a, {
    onEnter(x) { this.which = x[0].toInt32(); },
    onLeave(r) {
      const names = { 0x1f00: 'VENDOR', 0x1f01: 'RENDERER', 0x1f02: 'VERSION', 0x1f03: 'EXTENSIONS', 0x8b8c: 'SHADING_LANGUAGE_VERSION' };
      if (names[this.which]) {
        let s = 'null';
        try { s = r.readCString(); } catch (e) {}
        console.log('[WIT] glGetString(' + names[this.which] + ') = ' + s);
      }
    }
  });
});

console.log('[WIT] probe installed');
