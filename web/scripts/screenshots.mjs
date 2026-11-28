// Bildschirmfotos aller Bildschirme in drei Formaten: npm run screenshots -- <Zielordner> (vorher npm run build).
import { mkdir } from 'node:fs/promises';
import path from 'node:path';
import { chromium } from '@playwright/test';
import { starteVorschau } from './vorschau.mjs';

const FORMATE = { '360x800': [360, 800], '412x915': [412, 915], 'quer-800x360': [800, 360] };
const SCHRITTE = ['spielende', 'rundenende', 'dialog', 'ansage', 'spielen'];

const ziel = path.resolve(process.argv[2] ?? '../../screenshots');
const vorschau = await starteVorschau();
const browser = await chromium.launch();

// Grobe Stärke jeder Handkarte und ob sie jetzt spielbar ist.
const staerken = () => {
  const trumpf = document.querySelector('.trumpf-feld .trumpf').textContent.split(' ').at(-1);
  const sonder = { Zauberer: 40, Drache: 45, Fee: 2, Narr: 0, Bombe: 1 };
  return [...document.querySelectorAll('.hand button.karte')].map((k, i) => {
    const [name, zahl] = k.dataset.karte.split(' ');
    const wert = zahl ? Number(zahl) + (name === trumpf ? 20 : 0) : sonder[name] ?? 8;
    return { i, wert, spielbar: !k.classList.contains('gedimmt') };
  });
};
let siegSeed = 1;

for (const [format, [width, height]] of Object.entries(FORMATE)) {
  const ordner = path.join(ziel, format);
  await mkdir(ordner, { recursive: true });
  const context = await browser.newContext({ viewport: { width, height }, hasTouch: true, isMobile: true, deviceScaleFactor: 2 });
  const page = await context.newPage();
  const fotos = new Set();
  const klick = (id) => page.getByTestId(id).click();
  const foto = async (name, ganz = false) => {
    if (fotos.has(name)) return;
    fotos.add(name);
    await page.screenshot({ path: path.join(ordner, `${name}.png`), fullPage: ganz, animations: 'disabled' });
  };
  const art = async () => {
    for (;;) {
      await page.locator(SCHRITTE.map((s) => `[data-testid="${s}"]`).join(',')).first().waitFor();
      const a = await page.evaluate((s) => s.find((x) => document.querySelector(`[data-testid="${x}"]`)), SCHRITTE);
      if (a) return a;
    }
  };
  const starte = async (seed, spieler, stufe = 'leicht', pause = 0) => {
    await page.goto(`${vorschau.url}?seed=${seed}&pause=${pause}`);
    await page.evaluate(() => localStorage.clear());
    await page.reload();
    await page.locator(`input[name=spieler][value="${spieler}"]`).check({ force: true });
    await page.locator(`input[name=stufe][value="${stufe}"]`).check({ force: true });
    await klick('starten');
  };

  // Start, Ladeanzeige und Ladefehler
  let freigeben;
  const sperre = new Promise((r) => { freigeben = r; });
  await context.route('**/models/gen007-*.wznn', async (route) => { await sperre; await route.fulfill({ status: 404, body: '' }); });
  await page.goto(vorschau.url);
  await foto('start-laedt', true);
  freigeben();
  await page.getByRole('alert').waitFor();
  await foto('start-ladefehler', true);
  await context.unroute('**/models/gen007-*.wznn');
  await page.reload();
  await page.getByText('Alle Stufen sind bereit.').waitFor();
  await foto('start');
  for (const seite of ['regeln', 'info', 'datenschutz']) {
    await klick(`seite-${seite}`);
    await foto(seite);
    await klick('schliessen');
  }
  await page.goto(`${vorschau.url}auswertung/`);
  await foto('auswertung');
  await foto('auswertung-ganz', true);

  // Bot am Zug, Menü, Rückfragen
  await starte(5, 6, 'leicht', 60_000);
  await page.getByTestId('weiter').waitFor();
  await foto('tisch-bot-am-zug');
  await klick('menue');
  await foto('menue');
  await klick('beenden');
  await foto('rueckfrage-beenden');
  await klick('nein');
  await page.goto(`${vorschau.url}?pause=0`);
  await foto('start-angefangene-partie', true);
  await klick('neue-partie');
  await foto('rueckfrage-neue-partie');
  await klick('nein');

  // Ganze Partien; je Bildschirmart ein Foto
  for (const [seed, spieler] of [[1, 3], [4, 6], [1, 4], [2, 3]]) {
    await starte(seed, spieler);
    let runde = 1;
    for (;;) {
      const a = await art();
      const p = `${spieler}sp-`;
      if (a === 'spielende') {
        await foto(`${p}zertifikat`);
        break;
      }
      if (a === 'rundenende') {
        if (runde === 6) await foto(`${p}rundentafel`);
        runde++;
        await klick('naechste');
      } else if (a === 'dialog') {
        const titel = (await page.locator('[data-testid=dialog] h2').textContent()).split(':')[0].toLowerCase().replaceAll(' ', '-');
        await foto(`entscheidung-${titel}`);
        await page.getByTestId('option').first().click();
        if (await page.getByTestId('bestaetigen').count()) {
          await foto(`entscheidung-${titel}-gewaehlt`);
          await klick('bestaetigen');
        }
      } else if (a === 'ansage') {
        if (runde === 1) await foto(`${p}ansage-runde1`);
        if (runde >= 6) await foto(`${p}ansage`);
        if (runde === (spieler === 6 ? 10 : spieler === 3 ? 20 : 15)) await foto(`${p}ansage-letzte`);
        if (await page.getByTestId('gesperrt').count() && runde >= 4) {
          const gesperrt = Number((await page.getByTestId('gesperrt').textContent()).match(/\d+/)[0]);
          for (let i = Number(await page.getByTestId('zahl').textContent()); i < gesperrt; i++) await klick('mehr');
          await foto(`${p}ansage-gesperrt`);
        }
        while (await page.getByTestId('ansagen').isDisabled()) await klick('mehr');
        await klick('ansagen');
      } else {
        const karte = page.locator('.hand button.karte:not(.gedimmt)').first();
        if (runde >= 3 && await page.locator('.hand .gedimmt').count()) await foto(`${p}tisch-bedienen`);
        if (runde === 1) await foto(`${p}tisch-runde1`);
        if (runde >= 7 && await page.locator('.block .ablage .karte').count() >= spieler - 2) {
          await foto(`${p}tisch`);
          if (!fotos.has(`${p}kartenregel`)) {
            await page.locator('.block .ablage .karte').first().click();
            await foto(`${p}kartenregel`);
            await klick('zu');
            if (await page.getByTestId('letzter').isEnabled()) {
              await klick('letzter');
              await foto(`${p}letzter-stich`);
              await klick('zu');
            }
          }
        }
        await karte.click();
        if (runde >= 7) await foto(`${p}tisch-markiert`);
        if (runde === (spieler === 6 ? 10 : spieler === 3 ? 20 : 15)) await foto(`${p}tisch-letzte-runde`);
        await klick('spielen');
        if (await page.getByTestId('dialog').count() && await page.getByRole('button', { name: 'Andere Karte wählen' }).count()) {
          const n = (await page.locator('[data-testid=dialog] h2').textContent()).split(':')[0].toLowerCase();
          await foto(`entscheidung-${n}-spielen`);
        }
      }
    }
  }

  // Stichende: Der entschiedene Stich bleibt kurz liegen.
  await starte(1, 6, 'leicht', 700);
  const gewonnen = page.locator('.block td.gewinnt');
  while (!(await gewonnen.count())) {
    await page.waitForTimeout(100);
    if (await gewonnen.count()) break;
    if (await page.getByTestId('naechste').count()) await klick('naechste');
    else if (await page.getByTestId('dialog').count()) {
      await page.getByTestId('option').first().click();
      if (await page.getByTestId('bestaetigen').count()) await klick('bestaetigen');
    } else if (await page.getByTestId('ansagen').count()) await klick('ansagen');
    else if (await page.getByTestId('spielen').count()) {
      await page.locator('.hand button.karte:not(.gedimmt)').first().click();
      await klick('spielen');
    }
  }
  await foto('stichende');

  // Zertifikat bei Sieg: Partien zu dritt durchprobieren, bis eine einfache Spielweise gewinnt.
  for (let seed = format === '360x800' ? 1 : siegSeed; seed <= 200; seed++) {
    await starte(seed, 3);
    for (;;) {
      const a = await art();
      if (a === 'spielende') break;
      if (a === 'rundenende') await klick('naechste');
      else if (a === 'dialog') {
        await page.getByTestId('option').first().click();
        if (await page.getByTestId('bestaetigen').count()) await klick('bestaetigen');
      } else if (a === 'ansage') {
        // So viele Stiche, wie hohe Karten auf der Hand sind.
        const ziel = await page.evaluate(staerken).then((k) => k.filter((x) => x.wert >= 20 || x.wert === 13 || x.wert === 12).length);
        for (let i = 0; i < ziel && await page.getByTestId('mehr').isEnabled(); i++) await klick('mehr');
        if (await page.getByTestId('ansagen').isDisabled()) await klick(await page.getByTestId('mehr').isEnabled() ? 'mehr' : 'weniger');
        await klick('ansagen');
      } else {
        // Fehlen Stiche, die stärkste Karte, sonst die schwächste.
        const will = (await page.locator('.block td.ich[data-feld=lage]').textContent()).startsWith('fehlt');
        const karten = (await page.evaluate(staerken)).filter((k) => k.spielbar).sort((x, y) => (will ? y.wert - x.wert : x.wert - y.wert));
        await page.locator('.hand button.karte').nth(karten[0].i).click();
        await klick('spielen');
      }
    }
    const sieg = await page.locator('.zertifikat.sieg').count();
    await foto(sieg ? 'zertifikat-sieg' : 'zertifikat-niederlage');
    if (sieg) siegSeed = seed;
    if (fotos.has('zertifikat-sieg') && fotos.has('zertifikat-niederlage')) {
      console.log(`${format}: Sieg und Niederlage bis Seed ${seed}`);
      break;
    }
  }
  console.log(`${format}: ${fotos.size} Bilder`);
  await context.close();
}

await browser.close();
vorschau.ende();
console.log(`Bilder in ${ziel}`);
