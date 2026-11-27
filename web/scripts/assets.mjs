// Kopiert Engine, Worker und Modelle unter Namen mit Inhalts-Hash nach public/ und schreibt das Manifest src/manifest.gen.ts.
// Die Prüfsummen der Modelle kommen ins Manifest, damit sie mit den Dateinamen zusammen versioniert sind.
import { createHash } from 'node:crypto';
import { copyFile, mkdir, readFile, readdir, rm, stat, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ENGINE = {
  basis: { js: 'wasm/engine.js', wasm: 'wasm/engine.wasm' },
  simd: { js: 'wasm/simd/engine.js', wasm: 'wasm/simd/engine.wasm' },
};
const MODELLE = { policy: 'models/gen007.wznn', wert: 'models/wert006.wznn' };

const sha256 = (inhalt) => createHash('sha256').update(inhalt).digest('hex');

export async function erzeuge({ wurzel, ziel, manifest }) {
  for (const dir of ['wasm', 'models']) await rm(path.join(ziel, dir), { recursive: true, force: true });

  async function versioniert(datei) {
    const inhalt = await readFile(path.join(wurzel, datei));
    const summe = sha256(inhalt);
    const { dir, name, ext } = path.posix.parse(datei);
    const url = `${dir}/${name}-${summe.slice(0, 10)}${ext}`;
    await mkdir(path.join(ziel, dir), { recursive: true });
    await writeFile(path.join(ziel, url), inhalt);
    return { url, sha256: summe, bytes: inhalt.length };
  }

  const m = { worker: (await versioniert('wasm/worker.js')).url };
  for (const [variante, dateien] of Object.entries(ENGINE)) {
    m[variante] = { js: (await versioniert(dateien.js)).url, wasm: (await versioniert(dateien.wasm)).url };
  }
  const summen = await readFile(path.join(wurzel, 'models/SHA256SUMS'), 'utf-8');
  for (const [art, datei] of Object.entries(MODELLE)) {
    m[art] = await versioniert(datei);
    if (!summen.split('\n').includes(`${m[art].sha256}  ${path.basename(datei)}`)) {
      throw new Error(`${datei} passt nicht zu models/SHA256SUMS.`);
    }
  }
  for (const f of ['LICENSE', 'NOTICE', 'THIRD-PARTY-NOTICES']) await copyFile(path.join(wurzel, f), path.join(ziel, `${f}.txt`));
  await writeFile(manifest, `// Erzeugt von scripts/assets.mjs.\nexport const MANIFEST = ${JSON.stringify(m, null, 2)} as const;\n`);
}

async function neueste(dir) {
  let zeit = 0;
  for (const e of await readdir(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    zeit = Math.max(zeit, e.isDirectory() ? await neueste(p) : (await stat(p)).mtimeMs);
  }
  return zeit;
}

// Bricht ab, wenn die Engine fehlt oder älter ist als ihre Quellen.
async function pruefeStand(wurzel) {
  const fehler = (text) => {
    console.error(`${text}\nErst bauen: source ~/emsdk/emsdk_env.sh && wasm/build.sh (im Wurzelordner).`);
    process.exit(1);
  };
  const quellen = Math.max(
    await neueste(path.join(wurzel, 'engine')),
    ...(await Promise.all(['wasm/api.c', 'wasm/api.h', 'wasm/build.sh'].map(async (f) => (await stat(path.join(wurzel, f))).mtimeMs))),
  );
  for (const f of Object.values(ENGINE).flatMap(Object.values)) {
    const s = await stat(path.join(wurzel, f)).catch(() => null);
    if (!s) fehler(`${f} fehlt.`);
    if (s.mtimeMs < quellen) fehler(`${f} ist älter als die Quellen der Engine.`);
  }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const web = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
  const wurzel = path.resolve(web, '..');
  await pruefeStand(wurzel);
  await erzeuge({ wurzel, ziel: path.join(web, 'public'), manifest: path.join(web, 'src/manifest.gen.ts') });
}
