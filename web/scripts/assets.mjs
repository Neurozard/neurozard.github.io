// Holt die Ergebnisse von wasm/build.sh und die Modelle nach public/ (nicht versioniert), damit Vite sie unverändert ausliefert.
import { copyFile, mkdir, readdir, rm, stat } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const web = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const root = path.resolve(web, '..');

const ENGINE = ['engine.js', 'engine.wasm', 'simd/engine.js', 'simd/engine.wasm'];
const files = [
  ...ENGINE.map((f) => `wasm/${f}`),
  'wasm/worker.js',
  'models/gen004.wznn',
  'models/wert006.wznn',
  'models/SHA256SUMS',
];

function fail(text) {
  console.error(`${text}\nErst bauen: source ~/emsdk/emsdk_env.sh && wasm/build.sh (im Wurzelordner).`);
  process.exit(1);
}

async function newest(dir) {
  let time = 0;
  for (const e of await readdir(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    time = Math.max(time, e.isDirectory() ? await newest(p) : (await stat(p)).mtimeMs);
  }
  return time;
}

const sources = Math.max(
  await newest(path.join(root, 'engine')),
  ...(await Promise.all(['wasm/api.c', 'wasm/api.h', 'wasm/build.sh'].map(async (f) => (await stat(path.join(root, f))).mtimeMs))),
);
for (const f of ENGINE) {
  const s = await stat(path.join(root, 'wasm', f)).catch(() => null);
  if (!s) fail(`wasm/${f} fehlt.`);
  if (s.mtimeMs < sources) fail(`wasm/${f} ist älter als die Quellen der Engine.`);
}

for (const dir of ['wasm', 'models']) await rm(path.join(web, 'public', dir), { recursive: true, force: true });
for (const f of files) {
  const to = path.join(web, 'public', f);
  await mkdir(path.dirname(to), { recursive: true });
  await copyFile(path.join(root, f), to);
}
