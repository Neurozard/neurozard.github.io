// Test des Workers unter Node (P-09): node wasm/test_worker.mjs [--simd] [--stufe schwer] [--seed 1]
// Startet einen kleinen HTTP-Server für models/ (der Worker lädt per fetch), spielt eine Partie Mensch (zufällige legale Züge)
// gegen 5 Bots und prüft Prüfsummenfehler, unbekanntes Preset und die Sicht des Menschen.

import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { Worker } from 'node:worker_threads';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const args = process.argv.slice(2);
const opt = (name, def) => {
  const i = args.indexOf(name);
  return i >= 0 ? args[i + 1] : def;
};
const simd = args.includes('--simd');
const stufe = opt('--stufe', 'schwer');
const seed = Number(opt('--seed', '1'));

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
let failures = 0;
function check(cond, text) {
  if (!cond) {
    failures++;
    console.log(`  FEHLER: ${text}`);
  }
}

const server = createServer(async (req, res) => {
  const url = new URL(req.url, 'http://x');
  // /kaputt/: dieselben Modelle, aber eine falsche Prüfsumme für das Policy-Netz
  const p = url.pathname.replace(/^\/kaputt\//, '/models/');
  try {
    let body = await readFile(path.join(root, p));
    if (url.pathname === '/kaputt/SHA256SUMS') body = Buffer.from(body.toString().replace(/^[0-9a-f]/, (c) => (c === '0' ? '1' : '0')));
    res.writeHead(200);
    res.end(body);
  } catch {
    res.writeHead(404);
    res.end();
  }
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const base = `http://127.0.0.1:${server.address().port}`;

function startWorker() {
  const w = new Worker(new URL('./worker.js', import.meta.url), { workerData: { simd } });
  let next = 0;
  const pending = new Map();
  const fortschritt = [];
  w.on('message', (m) => {
    if (m.fortschritt) {
      fortschritt.push(m.fortschritt.geladen);
      return;
    }
    pending.get(m.id)(m.antwort);
    pending.delete(m.id);
  });
  const send = (msg) => new Promise((resolve) => {
    const id = next++;
    pending.set(id, resolve);
    w.postMessage({ ...msg, id });
  });
  return { send, fortschritt, stop: () => w.terminate() };
}

let rng = seed >>> 0 || 1;
function random(n) {
  rng ^= rng << 13; rng >>>= 0;
  rng ^= rng >>> 17;
  rng ^= rng << 5; rng >>>= 0;
  return rng % n;
}

// Prüfsummenfehler
{
  const w = startWorker();
  const r = await w.send({ typ: 'init', modelle: `${base}/kaputt/` });
  check(!r.ok && r.fehler.code === 'pruefsumme', `falsche Prüfsumme muss abgelehnt werden: ${JSON.stringify(r)}`);
  await w.stop();
}

// Fehlende Datei
{
  const w = startWorker();
  const r = await w.send({ typ: 'init', modelle: `${base}/fehlt/` });
  check(!r.ok && r.fehler.code === 'laden', `fehlende Modelle: ${JSON.stringify(r)}`);
  await w.stop();
}

const w = startWorker();
// Wie die Oberfläche: erst nur die Engine, eine Partie „leicht“ beginnen, dann die Modelle nachladen.
check((await w.send({ typ: 'engine' })).ok, 'engine');
check((await w.send({ typ: 'newGame', config: { spieler: 3, seed } })).ok, 'leicht ohne Modelle');
const init = await w.send({ typ: 'init', modelle: `${base}/models/`, fortschritt: true });
check(init.ok && init.protokoll === 1, `init: ${JSON.stringify(init)}`);
check(w.fortschritt.length > 0, 'Fortschritt gemeldet');
check((await w.send({ typ: 'state' })).ok, 'laufende Partie bleibt beim ersten Laden');
console.log(`init: ${JSON.stringify(init.zeiten)} Policy ${init.policy?.architektur}, Wertnetz ${init.wert?.architektur}`);

const bad = await w.send({ typ: 'newGame', config: { spieler: 6, seed, regeln: { preset: 'klassisch' } } });
check(!bad.ok && bad.fehler.code === 'regeln', 'unbekanntes Preset muss abgelehnt werden');

const ng = await w.send({ typ: 'newGame', config: { spieler: 6, mensch: 0, stufen: stufe, seed, regeln: { preset: '25-jahre-hausregel' } } });
check(ng.ok, `newGame: ${JSON.stringify(ng)}`);

const t0 = Date.now();
let botMs = [];
const beeilt = [];
let steps = 0;
for (;;) {
  const st = await w.send({ typ: 'state' });
  check(st.ok, 'state');
  if (st.spielende) {
    console.log(`Spielende nach ${steps} Schritten: Punkte ${st.punkte.join(' ')}, Sieger ${st.sieger.join(',')}`);
    break;
  }
  // Sicht des Menschen: nur die eigene Hand; keine Felder mit Händen oder dem Stapel anderer Spieler
  check(Array.isArray(st.hand) && st.hand.length <= st.runde, 'eigene Hand');
  for (const key of Object.keys(st)) check(!/haende|hände|stapel|wahrheit/i.test(key), `unerwartetes Feld ${key}`);
  check(!JSON.stringify(st.teilnehmer).includes('"hand"'), 'Teilnehmer ohne Hand');
  if (steps === 50 || steps === 51) {
    // Spielstand (P-11): Export, Import als Objekt bzw. Text; Sicht und Ereignisse bleiben gleich, ein manipulierter Stand nicht.
    const ex = await w.send({ typ: 'export' });
    check(ex.ok && ex.stand.format === 1 && ex.stand.aktionen.length > 0 && ex.spieler === 6, `export: ${JSON.stringify(ex.fehler)}`);
    const vorher = JSON.stringify([st, await w.send({ typ: 'events', n: 0 })]);
    const falsch = await w.send({ typ: 'import', stand: { ...ex.stand, preset: 'klassisch' } });
    check(!falsch.ok && falsch.fehler.code === 'regeln', `falsches Preset: ${JSON.stringify(falsch)}`);
    const halb = await w.send({ typ: 'import', stand: JSON.stringify(ex.stand).slice(0, -5) });
    check(!halb.ok && halb.fehler.code === 'spielstand', `abgeschnitten: ${JSON.stringify(halb)}`);
    const im = await w.send({ typ: 'import', stand: steps === 50 ? ex.stand : JSON.stringify(ex.stand) });
    check(im.ok && im.aktionen === ex.stand.aktionen.length, `import: ${JSON.stringify(im)}`);
    const nachher = JSON.stringify([await w.send({ typ: 'state' }), await w.send({ typ: 'events', n: 0 })]);
    check(vorher === nachher, 'Zustand und Ereignisse nach dem Import gleich');
  }
  if (st.menschAmZug) {
    const l = await w.send({ typ: 'legal' });
    check(l.ok && l.aktionen.length > 0, 'legale Aktionen');
    for (const a of l.aktionen) check(typeof a.text === 'string' && a.text.length > 0 && typeof a.typ === 'string', 'Typ und Text je Aktion');
    const a = l.aktionen[random(l.aktionen.length)];
    const r = await w.send({ typ: 'apply', aktion: a.id });
    check(r.ok, `apply ${a.id}: ${JSON.stringify(r.fehler)}`);
  } else if (stufe === 'schwer' && steps % 7 === 0) {
    // Suche in Scheiben: Während des botStep antwortet der Worker auf „beeilen“ sofort; „state“ wartet, bis der Zug fertig ist.
    const reihenfolge = [];
    const zug = w.send({ typ: 'botStep', zeitMs: 1500 }).then((r) => { reihenfolge.push('botStep'); return r; });
    await new Promise((f) => setTimeout(f, 30));
    const eile = await w.send({ typ: 'beeilen' });
    const stand = w.send({ typ: 'state' }).then((r) => { reihenfolge.push('state'); return r; });
    const r = await zug;
    check(eile.ok && typeof eile.rechnet === 'boolean', `beeilen: ${JSON.stringify(eile)}`);
    check(r.ok, `botStep mit beeilen: ${JSON.stringify(r.fehler)}`);
    if (eile.rechnet) {
      beeilt.push(r.nachBeeilenMs);
      check(r.scheiben > 0 && r.dauerMs < 1000, `beeilen beendet die Suche früh: ${r.dauerMs} ms, ${r.scheiben} Scheiben`);
    }
    check((await stand).ok, 'state während der Suche');
    check(reihenfolge.join() === 'botStep,state', `state wartet auf den Zug: ${reihenfolge.join()}`);
  } else {
    const r = await w.send({ typ: 'botStep' });
    check(r.ok, `botStep: ${JSON.stringify(r.fehler)}`);
    botMs.push(r.dauerMs);
  }
  steps++;
  if (failures > 20) break;
}
botMs = botMs.sort((a, b) => a - b);
console.log(`Bot-Züge: ${botMs.length}, Median ${botMs[botMs.length >> 1]?.toFixed(1)} ms, p95 ${botMs[Math.floor(botMs.length * 0.95)]?.toFixed(1)} ms, Partie ${((Date.now() - t0) / 1000).toFixed(1)} s`);
if (stufe === 'schwer') {
  beeilt.sort((a, b) => a - b);
  console.log(`beeilen: ${beeilt.length} Züge, danach Median ${beeilt[beeilt.length >> 1]?.toFixed(1)} ms, max ${beeilt.at(-1)?.toFixed(1)} ms`);
  check(beeilt.length > 5, 'beeilen kam während laufender Suchen');
}
const ev = await w.send({ typ: 'events', n: 0 });
check(ev.ok && ev.ereignisse.at(-1).typ === 'spielende', 'letztes Ereignis ist spielende');

await w.stop();
server.close();
console.log(failures ? `${failures} Fehler` : 'Worker-Test grün');
process.exit(failures ? 1 : 0);
