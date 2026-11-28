// Engine im Web Worker (Browser: new Worker('wasm/worker.js', {type: 'module'})); unter Node über worker_threads (Tests).
// Protokoll: wasm/PROTOKOLL.md.

// Variante mit SIMD ohne Angabe von `dateien`: Browser worker.js?simd, Node workerData {simd: true}.
const inBrowser = typeof self !== 'undefined' && typeof self.postMessage === 'function';
let port = inBrowser ? self : null;
let simd = false;
const setup = (async () => {
  if (inBrowser) {
    simd = new URL(import.meta.url).searchParams.has('simd');
  } else {
    const wt = await import('node:worker_threads');
    port = wt.parentPort;
    simd = Boolean(wt.workerData && wt.workerData.simd);
  }
})();

let engine = null;
let api = null;

// Suche der Stufe „schwer“ in Scheiben: Zwischen zwei Scheiben gibt der Worker die Ereignisschleife frei und nimmt Nachrichten an.
// 25 ms: Eine Scheibe endet erst nach einem ganzen Bündel von Welten (unter 1 ms, gemessen p5 13 Welten/ms); „beeilen“ wartet
// höchstens das Ende der laufenden Scheibe ab. Eine Pause kostet weniger als 0,1 ms.
const SCHEIBE_MS = 25;
let suche = null;   // {beeilen, seit, fertig}: die laufende Suche

// Pause ohne die Mindestwartezeit von setTimeout (4 ms bei verschachtelten Aufrufen). Im Browser eine Nachricht an sich selbst; sie
// reiht sich hinter schon eingetroffene Nachrichten der Seite ein. Node arbeitet die Nachrichten eines Ports dagegen in einem Zug ab
// (bis zu 1000), dort ließe die Pause nichts durch: setImmediate kommt nach den eingetroffenen Nachrichten.
let pause;
if (inBrowser) {
  const kanal = new MessageChannel();
  const geweckt = [];
  kanal.port1.onmessage = () => geweckt.shift()();
  pause = () => new Promise((weiter) => {
    geweckt.push(weiter);
    kanal.port2.postMessage(0);
  });
} else {
  pause = () => new Promise((weiter) => setImmediate(weiter));
}

async function botStep(msg) {
  const t = performance.now();
  let r = call('bot_begin', msg.zeitMs | 0);
  let scheiben = 0;
  if (r.ok && r.rechnet) {
    let fertig;
    const s = { beeilen: false, seit: 0, fertig: new Promise((f) => { fertig = f; }) };
    suche = s;
    try {
      while (r.ok && r.rechnet) {
        await pause();
        r = call('bot_slice', SCHEIBE_MS, s.beeilen ? 1 : 0);
        scheiben++;
      }
    } finally {
      suche = null;
      fertig();
    }
    if (s.beeilen) r.nachBeeilenMs = performance.now() - s.seit;
  }
  r.scheiben = scheiben;
  r.dauerMs = performance.now() - t;
  return r;
}

function beeile() {
  if (suche && !suche.beeilen) {
    suche.beeilen = true;
    suche.seit = performance.now();
  }
}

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

function loadEngine(dateien) {
  engineReady ||= startEngine(dateien).catch((e) => {
    engineReady = null;
    throw e;
  });
  return engineReady;
}

async function startEngine(dateien) {
  const { default: createEngine } = await import(dateien ? dateien.js : simd ? './simd/engine.js' : './engine.js');
  // Bei Dateinamen mit Inhalts-Hash findet engine.js seine .wasm-Datei nicht selbst.
  engine = await createEngine(dateien ? { locateFile: () => new URL(dateien.wasm, import.meta.url).href } : {});
  const s = 'string';
  const n = 'number';
  api = {
    load_models: engine.cwrap('api_load_models', s, [n, n, n, n]),
    new_game: engine.cwrap('api_new_game', s, [s]),
    state: engine.cwrap('api_state', s, []),
    legal: engine.cwrap('api_legal', s, []),
    apply: engine.cwrap('api_apply', s, [n]),
    bot_step: engine.cwrap('api_bot_step', s, [n]),
    bot_begin: engine.cwrap('api_bot_begin', s, [n]),
    bot_slice: engine.cwrap('api_bot_slice', s, [n, n]),
    events_since: engine.cwrap('api_events_since', s, [n]),
    export: engine.cwrap('api_export', s, []),
    import: engine.cwrap('api_import', s, [s]),
    sha256: engine.cwrap('api_sha256', s, [n, n]),
  };
}

async function init(msg) {
  const t0 = performance.now();
  await loadEngine(msg.dateien?.engine);
  const base = new URL(msg.modelle || '../models/', import.meta.url);
  // Ohne `dateien` stehen die Prüfsummen in SHA256SUMS neben den Modellen.
  const modelle = ['policy', 'wert'].map((art) => {
    const url = msg.dateien
      ? new URL(msg.dateien[art].url, import.meta.url)
      : new URL(msg[art] || (art === 'policy' ? 'gen007.wznn' : 'wert006.wznn'), base);
    return { url, name: url.pathname.split('/').pop(), sha256: msg.dateien?.[art].sha256 };
  });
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
  const [sums, ...inhalte] = await Promise.all([
    msg.dateien ? null : fetchOk(new URL('SHA256SUMS', base)).then((r) => r.text()).then(parseSums),
    ...modelle.map((m) => fetchBytes(m.url, onChunk)),
  ]);
  const tFetch = performance.now();
  for (const [i, { name, sha256: erwartet }] of modelle.entries()) {
    const want = sums ? sums.get(name) : erwartet;
    if (!want) {
      return { protokoll: 1, ok: false, fehler: { code: 'pruefsumme', text: `${name} steht nicht in SHA256SUMS.` } };
    }
    const got = await sha256(inhalte[i]);
    if (got !== want) {
      return {
        protokoll: 1, ok: false,
        fehler: { code: 'pruefsumme', text: `${name}: SHA-256 passt nicht (erwartet ${want}, erhalten ${got}). Datei beschädigt oder falsche Version.` },
      };
    }
  }
  const [policy, wert] = inhalte;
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
    await loadEngine(msg.dateien?.engine);
    return { protokoll: 1, ok: true, dauerMs: performance.now() - t };
  }
  if (msg.typ === 'init') return init(msg);
  if (!api) return { protokoll: 1, ok: false, fehler: { code: 'keine_engine', text: 'Erst init senden.' } };
  switch (msg.typ) {
    case 'newGame': return call('new_game', JSON.stringify(msg.config || {}));
    case 'state': return call('state');
    case 'legal': return call('legal');
    case 'apply': return call('apply', msg.aktion | 0);
    case 'botStep': return botStep(msg);
    case 'events': return call('events_since', msg.n | 0);
    case 'export': return call('export');
    case 'import': return call('import', typeof msg.stand === 'string' ? msg.stand : JSON.stringify(msg.stand ?? null));
    default: return { protokoll: 1, ok: false, fehler: { code: 'nachricht', text: `Unbekannte Nachricht „${msg.typ}“.` } };
  }
}

function onMessage(msg) {
  if (msg.typ === 'beeilen') {
    const rechnet = suche !== null;
    beeile();
    port.postMessage({ id: msg.id, antwort: { protokoll: 1, ok: true, rechnet } });
    return;
  }
  // Andere Nachrichten warten, bis eine laufende Suche fertig ist, und beschleunigen sie wie „beeilen“.
  const vorher = suche ? suche.fertig : null;
  beeile();
  setup.then(() => vorher).then(() => handle(msg)).then(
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
