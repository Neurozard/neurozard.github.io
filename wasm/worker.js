// Engine im Web Worker (Browser: new Worker('wasm/worker.js', {type: 'module'})); unter Node über worker_threads (Tests).
// Protokoll: wasm/PROTOKOLL.md.

// Variante mit SIMD: Browser worker.js?simd, Node workerData {simd: true}.
const inBrowser = typeof self !== 'undefined' && typeof self.postMessage === 'function';
let port = inBrowser ? self : null;
let createEngine = null;
const setup = (async () => {
  let simd = false;
  if (inBrowser) {
    simd = new URL(import.meta.url).searchParams.has('simd');
  } else {
    const wt = await import('node:worker_threads');
    port = wt.parentPort;
    simd = Boolean(wt.workerData && wt.workerData.simd);
  }
  createEngine = (await import(simd ? './simd/engine.js' : './engine.js')).default;
})();

let engine = null;
let api = null;

function call(name, ...args) {
  return JSON.parse(api[name](...args));
}

function withBytes(arrays, fn) {
  const ptrs = arrays.map((a) => {
    const p = engine._malloc(a.length);
    engine.HEAPU8.set(a, p);
    return p;
  });
  try {
    return fn(ptrs);
  } finally {
    ptrs.forEach((p) => engine._free(p));
  }
}

// crypto.subtle gibt es nur in sicheren Kontexten (https, localhost); im WLAN über http rechnet die Engine selbst.
async function sha256(bytes) {
  if (globalThis.crypto && globalThis.crypto.subtle) {
    const d = new Uint8Array(await globalThis.crypto.subtle.digest('SHA-256', bytes));
    return Array.from(d, (b) => b.toString(16).padStart(2, '0')).join('');
  }
  return withBytes([bytes], ([p]) => call('sha256', p, bytes.length).sha256);
}

class Ladefehler extends Error {}

async function fetchOk(url) {
  let r;
  try {
    r = await fetch(url);
  } catch (e) {
    throw new Ladefehler(`${url.pathname}: ${e.message}`);
  }
  if (!r.ok) throw new Ladefehler(`${url.pathname}: HTTP ${r.status}`);
  return r;
}

// Liest den Körper stückweise und meldet jedes Stück (Fortschrittsanzeige).
async function fetchBytes(url, onChunk) {
  const r = await fetchOk(url);
  const parts = [];
  let length = 0;
  try {
    for (const reader = r.body.getReader(); ;) {
      const { done, value } = await reader.read();
      if (done) break;
      parts.push(value);
      length += value.length;
      onChunk(value.length);
    }
  } catch (e) {
    throw new Ladefehler(`${url.pathname}: ${e.message}`);
  }
  const bytes = new Uint8Array(length);
  let at = 0;
  for (const p of parts) {
    bytes.set(p, at);
    at += p.length;
  }
  return bytes;
}

function parseSums(text) {
  const sums = new Map();
  for (const line of text.split('\n')) {
    const m = line.trim().match(/^([0-9a-f]{64})\s+\*?(\S+)$/);
    if (m) sums.set(m[2], m[1]);
  }
  return sums;
}

let engineReady = null;

function loadEngine() {
  engineReady ||= startEngine().catch((e) => {
    engineReady = null;
    throw e;
  });
  return engineReady;
}

async function startEngine() {
  engine = await createEngine();
  const s = 'string';
  const n = 'number';
  api = {
    load_models: engine.cwrap('api_load_models', s, [n, n, n, n]),
    new_game: engine.cwrap('api_new_game', s, [s]),
    state: engine.cwrap('api_state', s, []),
    legal: engine.cwrap('api_legal', s, []),
    apply: engine.cwrap('api_apply', s, [n]),
    bot_step: engine.cwrap('api_bot_step', s, []),
    events_since: engine.cwrap('api_events_since', s, [n]),
    sha256: engine.cwrap('api_sha256', s, [n, n]),
  };
}

async function init(msg) {
  const t0 = performance.now();
  await loadEngine();
  const base = new URL(msg.modelle || '../models/', import.meta.url);
  const policyName = msg.policy || 'gen007.wznn';
  const wertName = msg.wert || 'wert006.wznn';
  const tStart = performance.now();
  let geladen = 0;
  let gemeldet = 0;
  const onChunk = (bytes) => {
    geladen += bytes;
    const now = performance.now();
    if (!msg.fortschritt || now - gemeldet < 100) return;
    gemeldet = now;
    port.postMessage({ id: msg.id, fortschritt: { geladen } });
  };
  const [sumsText, policy, wert] = await Promise.all([
    fetchOk(new URL('SHA256SUMS', base)).then((r) => r.text()),
    fetchBytes(new URL(policyName, base), onChunk),
    fetchBytes(new URL(wertName, base), onChunk),
  ]);
  const tFetch = performance.now();
  const sums = parseSums(sumsText);
  for (const [name, bytes] of [[policyName, policy], [wertName, wert]]) {
    const want = sums.get(name);
    if (!want) {
      return { protokoll: 1, ok: false, fehler: { code: 'pruefsumme', text: `${name} steht nicht in SHA256SUMS.` } };
    }
    const got = await sha256(bytes);
    if (got !== want) {
      return {
        protokoll: 1, ok: false,
        fehler: { code: 'pruefsumme', text: `${name}: SHA-256 passt nicht (erwartet ${want}, erhalten ${got}). Datei beschädigt oder falsche Version.` },
      };
    }
  }
  const tHash = performance.now();
  const r = withBytes([policy, wert], ([pp, wp]) => call('load_models', pp, policy.length, wp, wert.length));
  const tLoad = performance.now();
  r.zeiten = {
    engineMs: tStart - t0, ladenMs: tFetch - tStart, hashMs: tHash - tFetch, parsenMs: tLoad - tHash, gesamtMs: tLoad - t0,
  };
  return r;
}

async function handle(msg) {
  if (msg.typ === 'engine') {
    const t = performance.now();
    await loadEngine();
    return { protokoll: 1, ok: true, dauerMs: performance.now() - t };
  }
  if (msg.typ === 'init') return init(msg);
  if (!api) return { protokoll: 1, ok: false, fehler: { code: 'keine_engine', text: 'Erst init senden.' } };
  switch (msg.typ) {
    case 'newGame': return call('new_game', JSON.stringify(msg.config || {}));
    case 'state': return call('state');
    case 'legal': return call('legal');
    case 'apply': return call('apply', msg.aktion | 0);
    case 'botStep': {
      const t = performance.now();
      const r = call('bot_step');
      r.dauerMs = performance.now() - t;
      return r;
    }
    case 'events': return call('events_since', msg.n | 0);
    default: return { protokoll: 1, ok: false, fehler: { code: 'nachricht', text: `Unbekannte Nachricht „${msg.typ}“.` } };
  }
}

function onMessage(msg) {
  setup.then(() => handle(msg)).then(
    (antwort) => port.postMessage({ id: msg.id, antwort }),
    (e) => {
      const code = e instanceof Ladefehler ? 'laden' : 'intern';
      port.postMessage({ id: msg.id, antwort: { protokoll: 1, ok: false, fehler: { code, text: String(e && e.message || e) } } });
    },
  );
}

// Im Browser sofort lauschen (Nachrichten vor dem Ende von setup gehen sonst verloren); unter Node puffert der Port.
if (inBrowser) self.onmessage = (e) => onMessage(e.data);
else setup.then(() => port.on('message', onMessage));
