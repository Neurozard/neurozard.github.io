// Prüft den fertigen Build (web/dist): Wortmarke, Bilddateien, externe Adressen, versionierte Dateinamen.
import { createHash } from 'node:crypto';
import { cpSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join, relative } from 'node:path';
import { fileURLToPath } from 'node:url';
import { expect, test } from '@playwright/test';
import { erzeuge } from '../scripts/assets.mjs';
import { zeichenDerOberflaeche, zeichenDerSchrift } from './schrift.mjs';

const dist = fileURLToPath(new URL('../dist', import.meta.url));
const AUSWERTUNG = 'auswertung/index.html';
const hinweis = readFileSync(new URL('../../HINWEIS.md', import.meta.url), 'utf-8').replace(/^#.*$/m, '').trim();
// Texte des Abschnitts „Quellen“ (Regelseite), wörtlich; in der Seite stehen sie unter data-zweck="quelle".
const quellen = JSON.parse(readFileSync(new URL('../src/quellen.json', import.meta.url), 'utf-8'));
const quellenTexte = [quellen.text, ...quellen.links.map((l) => l.text)];
const dateien = (ordner = dist) => readdirSync(ordner, { recursive: true, withFileTypes: true })
  .filter((e) => e.isFile())
  .map((e) => join(e.parentPath, e.name))
  .map((pfad) => ({ name: relative(ordner, pfad), inhalt: readFileSync(pfad) }));
const sha256 = (inhalt) => createHash('sha256').update(inhalt).digest('hex');

test('„Wizard“ steht nur im Hinweistext und in den Quellen', () => {
  const mitHinweis = [], mitQuellen = [];
  expect(quellenTexte.filter((t) => t.includes('Wizard'))).toHaveLength(2);   // Quellentext und Linktext der 30-Jahre-Edition
  for (const { name, inhalt } of dateien()) {
    let text = inhalt.toString('utf-8');
    if (text.includes(hinweis)) {
      mitHinweis.push(name);
      text = text.replace(hinweis, '');
    }
    if (quellenTexte.some((t) => text.includes(t))) {
      mitQuellen.push(name);
      for (const t of quellenTexte) text = text.replace(t, '');
    }
    // Die Adressen der Quellen schreiben das Wort klein; groß geschrieben steht es sonst nirgends.
    expect(text.includes('Wizard'), name).toBe(false);
  }
  expect(mitHinweis.sort()).toEqual(['NOTICE.txt', expect.stringMatching(/^assets\/index-.*\.js$/), AUSWERTUNG]);
  // Die Quellen stehen nur im Skript der Regelseite, nicht im Titel oder HTML.
  expect(mitQuellen).toEqual([expect.stringMatching(/^assets\/index-.*\.js$/)]);
});

test('keine Bilddateien', () => {
  const erlaubt = /\.(html|css|js|wasm|wznn|woff2)$|^(LICENSE|NOTICE|THIRD-PARTY-NOTICES|schrift\/OFL)\.txt$/;
  for (const { name, inhalt } of dateien()) {
    expect(name).toMatch(erlaubt);
    expect(inhalt.toString('latin1'), name).not.toMatch(/data:image|^(\x89PNG|GIF8|\xff\xd8\xff)/);
    // Eingebettetes SVG gibt es allein für die Datendiagramme der Auswertung.
    if (name !== AUSWERTUNG) expect(inhalt.toString('latin1'), name).not.toContain('<svg');
  }
});

test('die Auswertung ist fertiges HTML: Diagramme nur aus Linien, Punkten und Text, kein Skript', () => {
  const html = readFileSync(join(dist, AUSWERTUNG), 'utf-8');
  const svg = html.match(/<svg.*?<\/svg>/gs);
  expect(svg.length).toBeGreaterThan(15);
  // Nur einfache Zeichenelemente und Text, nur die dafür nötigen Attribute.
  expect(html.match(/<svg/gi)).toHaveLength(svg.length);
  const marken = svg.flatMap((s) => [...s.matchAll(/<([^\s/>]+)([^>]*)>/g)]);
  expect([...new Set(marken.map((m) => m[1]))].sort()).toEqual(['circle', 'g', 'path', 'rect', 'svg', 'text', 'title']);
  const attribute = new Set(marken.flatMap((m) => [...m[2].matchAll(/([^\s=/"]+)="[^"]*"/g)].map((a) => a[1])));
  expect([...attribute].sort()).toEqual([
    'aria-hidden', 'aria-label', 'class', 'cx', 'cy', 'd', 'focusable', 'height', 'r', 'role', 'text-anchor', 'viewBox', 'width', 'x', 'y',
  ]);
  // Keine Verweise nach außen: weder als Attribut noch als Element noch über CSS.
  for (const s of svg) expect(s).not.toMatch(/href|url\(|<(image|use|foreignObject|style|a)\b|:\/\//i);
  expect(html).not.toMatch(/xlink:|url\(|<(image|use|foreignObject|style)\b/i);
  expect(html).not.toMatch(/<script|<!--diagramm|\son\w+=|style=|NaN|undefined/);
  expect(html).toContain('Alle Diagramme sind aus eigenen Messdaten erzeugt.');
});

test('Messdaten und Build nennen weder Rechner noch Pfade', () => {
  const daten = fileURLToPath(new URL('../../analyse/daten', import.meta.url));
  for (const { name, inhalt } of [...dateien(daten), ...dateien()]) {
    // /home/web_user ist das feste Scheinverzeichnis der Emscripten-Laufzeit im Browser.
    expect(inhalt.toString('latin1').replaceAll('/home/web_user', ''), name).not.toMatch(/arch-nemesis|yama|\/home\/|CLW_/i);
  }
});

test('externe Adressen sind nur die Links auf Info, Datenschutz und die Quellen der Regeln', () => {
  const gefunden = new Set();
  for (const { name, inhalt } of dateien()) {
    // Die Lizenztexte nennen Adressen, rufen aber nichts auf.
    if (['schrift/OFL.txt', 'LICENSE.txt', 'THIRD-PARTY-NOTICES.txt'].includes(name)) continue;
    for (const m of inhalt.toString('latin1').matchAll(/(?:https?|wss?):\/\/[^\s"'`<>()\\]+/g)) gefunden.add(m[0]);
  }
  expect([...gefunden].sort()).toEqual([
    'https://blog.amigo-spiele.de/2021/06/30/sonderkarten-wizard-jubilaeumsedition/',
    'https://blog.amigo-spiele.de/2026/03/19/wizard-regel-faq/',
    'https://docs.github.com/de/site-policy/privacy-policies/github-general-privacy-statement',
    'https://github.com/neurozard/neurozard.github.io',
    'https://www.amigo-spiele.de/kartenspiele/wizard-30-jahre-edition_2601_1258',
  ]);
});

test('kein Favicon-Abruf: leeres Symbol, von der Richtlinie erlaubt', () => {
  const html = readFileSync(join(dist, 'index.html'), 'utf-8');
  expect(html).toContain('<link rel="icon" href="data:,">');
  expect(html.replaceAll('&#39;', "'")).toContain("img-src 'self' data:");
});

test('Engine, Worker und Modelle tragen den Hash ihres Inhalts im Namen', () => {
  const versioniert = dateien().filter(({ name }) => /^(wasm|models)\//.test(name));
  expect(versioniert).toHaveLength(7);
  for (const { name, inhalt } of versioniert) expect(name).toContain(`-${sha256(inhalt).slice(0, 10)}.`);
});

test('ein anderes Modell ändert nur seinen Dateinamen und das Manifest', async ({}, info) => {
  const wurzel = info.outputPath('wurzel');
  for (const f of ['wasm/worker.js', 'wasm/engine.js', 'wasm/engine.wasm', 'wasm/simd', 'models', 'LICENSE', 'NOTICE', 'THIRD-PARTY-NOTICES']) {
    cpSync(fileURLToPath(new URL(`../../${f}`, import.meta.url)), join(wurzel, f), { recursive: true });
  }
  const lauf = async (name) => {
    const ziel = info.outputPath(name);
    const manifest = info.outputPath(`${name}.ts`);
    await erzeuge({ wurzel, ziel, manifest });
    return {
      namen: dateien(ziel).map((d) => `${d.name} ${sha256(d.inhalt)}`).sort(),
      manifest: JSON.parse(readFileSync(manifest, 'utf-8').match(/= (\{.*\}) as const/s)[1]),
    };
  };
  const vorher = await lauf('vorher');

  const modell = join(wurzel, 'models/gen007.wznn');
  const inhalt = readFileSync(modell);
  const alt = sha256(inhalt);
  inhalt[inhalt.length - 1] ^= 1;
  writeFileSync(modell, inhalt);
  await expect(lauf('ohne-summe')).rejects.toThrow('SHA256SUMS');
  const summen = join(wurzel, 'models/SHA256SUMS');
  writeFileSync(summen, readFileSync(summen, 'utf-8').replace(alt, sha256(inhalt)));
  const nachher = await lauf('nachher');

  const weg = vorher.namen.filter((n) => !nachher.namen.includes(n));
  const neu = nachher.namen.filter((n) => !vorher.namen.includes(n));
  expect(weg).toEqual([expect.stringContaining(vorher.manifest.policy.url)]);
  expect(neu).toEqual([expect.stringContaining(nachher.manifest.policy.url)]);
  expect(nachher.manifest.policy.url).not.toBe(vorher.manifest.policy.url);
  expect({ ...nachher.manifest, policy: null }).toEqual({ ...vorher.manifest, policy: null });
});

test('die Fremdlizenzen nennen die Emscripten-Version des Builds', () => {
  const version = readFileSync(new URL('../../wasm/EMSDK_VERSION', import.meta.url), 'utf-8').trim();
  expect(readFileSync(join(dist, 'THIRD-PARTY-NOTICES.txt'), 'utf-8')).toContain(`Emscripten ${version}`);
});

const SCHNITTE = ['FiraSans-Regular.woff2', 'FiraSans-Bold.woff2'];
const fehlende = (zeichen) => SCHNITTE.flatMap((datei) => {
  const vorhanden = zeichenDerSchrift(join(dist, 'schrift', datei));
  return [...zeichen].filter((z) => !vorhanden.has(z.codePointAt(0)))
    .map((z) => `${z} U+${z.codePointAt(0).toString(16).toUpperCase().padStart(4, '0')} fehlt in ${datei}`);
});

test('jedes Zeichen der Oberfläche außer den Sonderkarten-Symbolen steht in der Schrift', () => {
  const { text, farben } = zeichenDerOberflaeche();
  for (const z of ['A', 'ä', '„', '−', ...farben]) expect(text.has(z), z).toBe(true);
  expect(fehlende(text)).toEqual([]);
});

test('die Sonderkarten-Symbole unterscheiden sich untereinander und von den Farbsymbolen', () => {
  const { sonderkarten, farben } = zeichenDerOberflaeche();
  expect(sonderkarten).toHaveLength(7);
  expect(farben).toHaveLength(4);
  expect(new Set([...sonderkarten, ...farben]).size).toBe(11);
});

test('die Sonderkarten-Symbole stehen in der Schrift', () => {
  expect(fehlende(zeichenDerOberflaeche().sonderkarten)).toEqual([]);
});
