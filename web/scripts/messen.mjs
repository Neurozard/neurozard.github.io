// Messwerte zum fertigen Build (npm run build vorher): Größen, Ladezeiten und Bot-Züge „schwer“ unter vite preview.
import { readdirSync, readFileSync } from 'node:fs';
import { join, relative } from 'node:path';
import { cpus } from 'node:os';
import { fileURLToPath } from 'node:url';
import { gzipSync } from 'node:zlib';
import { chromium } from '@playwright/test';
import { starteVorschau } from './vorschau.mjs';

const dist = fileURLToPath(new URL('../dist', import.meta.url));
const kb = (b) => (b / 1000).toFixed(1);

console.log('| Datei | roh (kB) | gzip (kB) |\n| --- | ---: | ---: |');
const summen = { ohne: [0, 0], mit: [0, 0] };
for (const e of readdirSync(dist, { recursive: true, withFileTypes: true }).filter((x) => x.isFile())) {
  const pfad = join(e.parentPath, e.name);
  const name = relative(dist, pfad);
  const inhalt = readFileSync(pfad);
  const gz = gzipSync(inhalt, { level: 9 }).length;
  console.log(`| ${name} | ${kb(inhalt.length)} | ${kb(gz)} |`);
  for (const s of name.endsWith('.wznn') ? [summen.mit] : [summen.mit, summen.ohne]) {
    s[0] += inhalt.length;
    s[1] += gz;
  }
}
console.log(`| gesamt ohne Modelle | ${kb(summen.ohne[0])} | ${kb(summen.ohne[1])} |`);
console.log(`| gesamt mit Modellen | ${kb(summen.mit[0])} | ${kb(summen.mit[1])} |\n`);

const quantil = (a, q) => [...a].sort((x, y) => x - y)[Math.min(a.length - 1, Math.floor(a.length * q))];
const vorschau = await starteVorschau();
const browser = await chromium.launch();
console.log(`${cpus()[0].model}, ${cpus().length} Threads; Chromium ${browser.version()} (headless)`);

// Zeiten ab Seitenaufruf, je Lauf mit leerem Zwischenspeicher.
async function seite(adresse) {
  const context = await browser.newContext({ viewport: { width: 360, height: 800 } });
  await context.addInitScript(() => {
    window.mess = { leicht: null, modelle: null, zuege: [] };
    new MutationObserver(() => {
      const m = window.mess;
      if (m.leicht === null && document.querySelector('[data-testid=starten]:enabled')) m.leicht = performance.now();
      if (m.modelle === null && document.body?.textContent.includes('Alle Stufen sind bereit.')) m.modelle = performance.now();
    }).observe(document, { subtree: true, childList: true, attributes: true });
    const Echt = Worker;
    window.Worker = class extends Echt {
      constructor(...a) {
        super(...a);
        this.addEventListener('message', (e) => {
          const r = e.data.antwort;
          if (r?.ereignisse && r.dauerMs !== undefined) window.mess.zuege.push(r.dauerMs);
        });
      }
    };
  });
  const page = await context.newPage();
  await page.goto(adresse);
  await page.waitForFunction(() => window.mess.leicht !== null && window.mess.modelle !== null);
  return { context, page };
}

for (const [name, schalter] of [['mit SIMD', ''], ['ohne SIMD', '?simd=0']]) {
  const leicht = [];
  const modelle = [];
  for (let i = 0; i < 10; i++) {
    const { context, page } = await seite(`${vorschau.url}${schalter}`);
    const m = await page.evaluate(() => window.mess);
    leicht.push(m.leicht);
    modelle.push(m.modelle);
    await context.close();
  }
  console.log(`${name}: „leicht“ spielbar Median ${quantil(leicht, 0.5).toFixed(0)} ms (max ${Math.max(...leicht).toFixed(0)}), ` +
    `Modelle geladen Median ${quantil(modelle, 0.5).toFixed(0)} ms (max ${Math.max(...modelle).toFixed(0)}), 10 Läufe`);

  const { context, page } = await seite(`${vorschau.url}?seed=1&pause=0${schalter.replace('?', '&')}`);
  await page.locator('input[name=stufe][value=schwer]').check({ force: true });
  await page.getByTestId('starten').click();
  // Immer die erste angebotene Möglichkeit, bis genug Bot-Züge gemessen sind.
  const alle = ['rundenende', 'dialog', 'ansage', 'spielen'];
  while ((await page.evaluate(() => window.mess.zuege.filter((d) => d > 50).length)) < 200) {
    await page.locator(alle.map((s) => `[data-testid="${s}"]`).join(',')).first().waitFor();
    const art = await page.evaluate((a) => a.find((s) => document.querySelector(`[data-testid="${s}"]`)), alle);
    if (art === 'rundenende') await page.getByTestId('naechste').click();
    else if (art === 'dialog') {
      await page.getByTestId('option').first().click();
      if (await page.getByTestId('bestaetigen').count()) await page.getByTestId('bestaetigen').click();
    } else if (art === 'ansage') {
      await page.locator('.zahlen button:not(.haupt):enabled').first().click();
      await page.getByTestId('ansagen').click();
    } else if (art === 'spielen') {
      await page.locator('.hand button.karte:not(.gedimmt)').first().click();
      await page.getByTestId('spielen').click();
    }
  }
  const z = await page.evaluate(() => window.mess.zuege);
  const gesucht = z.filter((d) => d > 50);
  console.log(`${name}: Bot-Zug „schwer“ mit Suche Median ${quantil(gesucht, 0.5).toFixed(1)} ms, p95 ${quantil(gesucht, 0.95).toFixed(1)} ms ` +
    `(${gesucht.length} Züge); alle Züge Median ${quantil(z, 0.5).toFixed(1)} ms, p95 ${quantil(z, 0.95).toFixed(1)} ms (${z.length}, ` +
    `davon ${z.length - gesucht.length} ohne Wahl)`);
  await context.close();
}

await browser.close();
vorschau.ende();
