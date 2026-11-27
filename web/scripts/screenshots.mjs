// Bildschirmfotos aller Bildschirme bei 360×800: npm run screenshots -- <Zielordner> (vorher npm run build).
import { mkdir } from 'node:fs/promises';
import path from 'node:path';
import { chromium } from '@playwright/test';
import { starteVorschau } from './vorschau.mjs';

const ziel = path.resolve(process.argv[2] ?? '../../screenshots');
await mkdir(ziel, { recursive: true });
const vorschau = await starteVorschau();
const browser = await chromium.launch();
const context = await browser.newContext({ viewport: { width: 360, height: 800 }, hasTouch: true, isMobile: true, deviceScaleFactor: 2 });
const page = await context.newPage();
const fotos = new Map();

async function foto(name, ganz = true) {
  if (fotos.has(name)) return;
  fotos.set(name, `${String(fotos.size + 1).padStart(2, '0')}-${name}.png`);
  await page.screenshot({ path: path.join(ziel, fotos.get(name)), fullPage: ganz });
}

const klick = (id) => page.getByTestId(id).click();

// Ladeanzeige und Ladefehler
let freigeben;
const sperre = new Promise((r) => { freigeben = r; });
await context.route('**/models/gen007-*.wznn', async (route) => { await sperre; await route.fulfill({ status: 404, body: '' }); });
await page.goto(vorschau.url);
await foto('start-laedt');
freigeben();
await page.getByRole('alert').waitFor();
await foto('start-ladefehler');
await context.unroute('**/models/gen007-*.wznn');
await page.reload();
await page.getByText('Alle Stufen sind bereit.').waitFor();
await foto('start');

for (const seite of ['regeln', 'info', 'datenschutz']) {
  await klick(`seite-${seite}`);
  await foto(seite, false);
  if (seite === 'regeln') {
    await page.getByTestId('seite').evaluate((d) => { d.scrollTop = d.scrollHeight; });
    await foto('regeln-ende', false);
  }
  await klick('schliessen');
}

// Laufende Anzeige mit Bot-Zügen
await page.goto(`${vorschau.url}?seed=5&pause=400`);
await klick('starten');
await page.getByTestId('weiter').waitFor();
await page.locator('.stich figure').nth(1).waitFor({ timeout: 20_000 }).catch(() => {});

// Eine ganze Partie, je Bildschirmart ein Foto
async function partie(adresse, spieler) {
  await page.goto(`${vorschau.url}${adresse}`);
  await page.locator(`input[name=spieler][value="${spieler}"]`).check({ force: true });
  await klick('starten');
  const alle = ['spielende', 'rundenende', 'dialog', 'ansage', 'spielen'];
  let runde = 0;
  for (;;) {
    await page.locator(alle.map((s) => `[data-testid="${s}"]`).join(',')).first().waitFor();
    const art = await page.evaluate((a) => a.find((s) => document.querySelector(`[data-testid="${s}"]`)), alle);
    if (!art) continue;
    if (art === 'spielende') {
      await foto(`spielende`);
      return;
    }
    if (art === 'rundenende') {
      if (++runde >= 5) await foto('rundenende');
      await klick('naechste');
    } else if (art === 'dialog') {
      const titel = await page.locator('[data-testid=dialog] h2').textContent();
      await foto(`dialog-${titel.split(':')[0].toLowerCase().replaceAll(' ', '-')}`);
      await page.getByTestId('option').first().click();
      if (await page.getByTestId('bestaetigen').count()) await klick('bestaetigen');
    } else if (art === 'ansage') {
      if (await page.getByTestId('gesperrt').count() && runde >= 4) await foto('ansage-gesperrt');
      else if (runde >= 6) await foto('ansage');
      await page.locator('.zahlen button:enabled').first().click();
      await klick('ansagen');
    } else {
      await page.locator('.hand button.karte:enabled').first().click();
      if (runde >= 8 && await page.locator('.stich figure').count() >= 2) await foto('tisch');
      if (runde >= 3 && await page.locator('.hand .gedimmt').count()) await foto('tisch-gedimmt');
      if (spieler === 3 && runde === 19) await foto('tisch-20-karten');
      if (spieler === 6 && runde >= 7 && await page.locator('.stich figure').count() === 5) await foto('tisch-6-spieler');
      await klick('spielen');
    }
  }
}

await partie('?seed=1&pause=0', 4);
await partie('?seed=2&pause=0', 3);
await partie('?seed=4&pause=0', 6);

// Querformat zur Kontrolle
await page.setViewportSize({ width: 800, height: 360 });
await page.goto(`${vorschau.url}?seed=1&pause=0`);
await page.locator('input[name=spieler][value="4"]').check({ force: true });
await klick('starten');
await page.getByTestId('ansage').waitFor();
await foto('quer-800x360');

await browser.close();
vorschau.ende();
console.log(`${fotos.size} Bilder in ${ziel}:\n${[...fotos.values()].join('\n')}`);
