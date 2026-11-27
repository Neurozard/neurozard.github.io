// Liest, welche Zeichen eine WOFF2-Datei enthält, und sammelt die Zeichen, die die Oberfläche anzeigen kann.
import { readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { brotliDecompressSync } from 'node:zlib';

// Tabellennummern des WOFF2-Verzeichnisses: nur die bis loca sind hier von Bedeutung, 63 heißt „Name folgt“.
const CMAP = 0;
const GLYF = 10;
const LOCA = 11;

function cmapTabelle(datei) {
  const woff = readFileSync(datei);
  if (woff.toString('latin1', 0, 4) !== 'wOF2') throw new Error(`${datei} ist keine WOFF2-Datei.`);
  let an = 48;
  const zahl = () => {
    let wert = 0;
    for (;;) {
      const b = woff[an++];
      wert = wert * 128 + (b & 0x7f);
      if (!(b & 0x80)) return wert;
    }
  };
  let beginn = 0;
  let cmap = null;
  for (let i = woff.readUInt16BE(12); i > 0; i--) {
    const merkmale = woff[an++];
    const tabelle = merkmale & 0x3f;
    if (tabelle === 63) an += 4;
    const umgeformt = tabelle === GLYF || tabelle === LOCA ? merkmale >> 6 !== 3 : merkmale >> 6 !== 0;
    let laenge = zahl();
    if (umgeformt) laenge = zahl();
    if (tabelle === CMAP) cmap = [beginn, beginn + laenge];
    beginn += laenge;
  }
  const daten = brotliDecompressSync(woff.subarray(an, an + woff.readUInt32BE(20)));
  return daten.subarray(...cmap);
}

// Codepunkte aus den Unterabschnitten im Format 4 und 12.
export function zeichenDerSchrift(datei) {
  const t = cmapTabelle(datei);
  const zeichen = new Set();
  for (let i = 0; i < t.readUInt16BE(2); i++) {
    const s = t.subarray(t.readUInt32BE(8 + 8 * i));
    const format = s.readUInt16BE(0);
    if (format === 12) {
      for (let g = 0; g < s.readUInt32BE(12); g++) {
        for (let c = s.readUInt32BE(16 + 12 * g); c <= s.readUInt32BE(20 + 12 * g); c++) zeichen.add(c);
      }
    } else if (format === 4) {
      const n = s.readUInt16BE(6) / 2;
      for (let g = 0; g < n; g++) {
        const ende = s.readUInt16BE(14 + 2 * g);
        const anfang = s.readUInt16BE(16 + 2 * n + 2 * g);
        const delta = s.readUInt16BE(16 + 4 * n + 2 * g);
        const stelle = 16 + 6 * n + 2 * g;
        const abstand = s.readUInt16BE(stelle);
        for (let c = anfang; c <= ende && c < 0xffff; c++) {
          const glyphe = abstand ? s.readUInt16BE(stelle + abstand + 2 * (c - anfang)) : (c + delta) & 0xffff;
          if (glyphe) zeichen.add(c);
        }
      }
    }
  }
  return zeichen;
}

const wurzel = fileURLToPath(new URL('../..', import.meta.url));
const lies = (f) => readFileSync(join(wurzel, f), 'utf-8');
const ordner = (d, endung) => readdirSync(join(wurzel, d), { recursive: true })
  .filter((f) => f.endsWith(endung) && !f.endsWith('.gen.ts'))
  .map((f) => join(d, f));

// Alle druckbaren ASCII-Zeichen und alles darüber aus den Quellen, die Text auf den Bildschirm bringen (ohne Kommentare).
export function zeichenDerOberflaeche() {
  const karten = lies('web/src/karten.ts');
  const zeichenIn = (name) => {
    const block = karten.match(new RegExp(`const ${name}\\b[^=]*= \\{(.*?)\\n\\};`, 's'))[1];
    return [...block.matchAll(/zeichen: '(.)/gu)].map((m) => m[1]);
  };
  const sonderkarten = zeichenIn('SONDERKARTEN');
  const farben = zeichenIn('FARBEN');

  const text = new Set(Array.from({ length: 95 }, (_, i) => String.fromCharCode(32 + i)));
  const quellen = [
    ...ordner('web/src', '.ts'), 'web/index.html', 'web/auswertung/index.html', 'web/scripts/diagramme.mjs',
    'HINWEIS.md', 'wasm/api.c', 'wasm/worker.js', ...ordner('engine', '.c'),
  ];
  for (const f of quellen) {
    const inhalt = lies(f)
      .replace(/\/\*.*?\*\//gs, '')
      .replace(/(^|\s)\/\/.*$/gm, '')
      .replace(/\\u([0-9a-f]{4})/gi, (_, hex) => String.fromCharCode(parseInt(hex, 16)));
    // Die weiche Trennstelle hat keine eigene Glyphe.
    for (const z of inhalt.replaceAll('\u00ad', '')) if (z.codePointAt(0) > 126) text.add(z);
  }
  for (const z of sonderkarten) text.delete(z);
  return { text, sonderkarten, farben };
}
