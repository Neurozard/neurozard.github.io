// Spielstand im localStorage: Neuladen mitten in der Partie, Fortsetzen, kaputte Stände, gesperrter Speicher.
import { expect, klickeDurch, pruefeMasse, starte, test } from './hilfen.mjs';

const SCHLUESSEL = 'neurozard.spielstand';
const SONDERDIALOGE = ['Trumpffarbe wählen', 'Werwolf: Trumpf bestimmen', 'Jongleur: Gib eine Karte nach links weiter', 'Wolke: Ändere deine Ansage'];

const gespeichert = (page) => page.evaluate((k) => JSON.parse(localStorage.getItem(k)), SCHLUESSEL);
const hand = (page) => page.locator('.hand button.karte').evaluateAll((knoepfe) => knoepfe.map((k) => k.dataset.karte));

// Bricht klickeDurch an der ersten Stelle ab, an der `bedingung` zutrifft.
async function spieleBis(page, bedingung) {
  const halt = new Error('halt');
  await expect(klickeDurch(page, {
    beiSchritt: async (art) => {
      if (await bedingung(art)) throw halt;
    },
  })).rejects.toBe(halt);
}

// Lädt die Seite neu (ohne Seed, Anzeige ohne Pause) und setzt die Partie fort.
async function ladeUndSetzeFort(page, text, { meldung = true } = {}) {
  await page.goto('/?pause=0');
  await expect(page.getByTestId('gespeichert')).toContainText(text);
  await expect(page.getByTestId('starten')).toHaveCount(0);
  await pruefeMasse(page);
  await page.getByTestId('fortsetzen').click();
  // Ziehen die Bots sofort weiter, steht die Meldung nur einen Augenblick.
  if (meldung) await expect(page.getByTestId('meldung')).toContainText('Partie fortgesetzt');
}

async function spieleZuEnde(page, runden) {
  const bilanz = await klickeDurch(page);
  expect(bilanz.runden).toBe(runden);
  await expect(page.getByTestId('spielende')).toBeVisible();
  expect(await gespeichert(page)).toBeNull();
  await page.getByTestId('zum-start').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  await expect(page.getByTestId('gespeichert')).toHaveCount(0);
}

test('mitten in einer Runde neu laden, fortsetzen und zu Ende spielen', async ({ page }) => {
  await starte(page, { spieler: 6 });
  await klickeDurch(page, { runden: 2 });
  let karten = 0;
  await spieleBis(page, (art) => art === 'spielen' && ++karten === 3);
  const stand = await gespeichert(page);
  expect(stand).toMatchObject({ runde: 3, runden: 10, spieler: 6, stufe: 'leicht', stand: { format: 1, preset: '25-jahre-hausregel' } });
  const vorher = await hand(page);
  const stich = await page.locator('.block .ablage .karte').count();
  await ladeUndSetzeFort(page, 'Runde 3 von 10, 6 Spieler. Gegner: Lehrling (leicht).');
  await expect(page.getByTestId('spielen')).toBeVisible();
  expect(await hand(page)).toEqual(vorher);
  await expect(page.locator('.block .ablage .karte')).toHaveCount(stich);
  await spieleZuEnde(page, 8);
});

test('während einer Sonderkarten-Entscheidung neu laden', async ({ page }) => {
  await starte(page);
  let titel = '';
  await spieleBis(page, async (art) => {
    if (art !== 'dialog') return false;
    titel = await page.locator('[data-testid=dialog] h2').textContent();
    return SONDERDIALOGE.includes(titel);
  });
  const optionen = await page.getByTestId('option').allTextContents();
  const runde = (await gespeichert(page)).runde;
  await ladeUndSetzeFort(page, `Runde ${runde} von 15`);
  await expect(page.locator('[data-testid=dialog] h2')).toHaveText(titel);
  expect(await page.getByTestId('option').allTextContents()).toEqual(optionen);
  console.log(`  Dialog in Runde ${runde}: ${titel}`);
  await spieleZuEnde(page, 16 - runde);
});

test('während die Bots ziehen neu laden', async ({ page }) => {
  // Lange Anzeigedauer: Die Engine hat den ersten Bot-Zug schon gerechnet und gespeichert, die Anzeige steht noch.
  await starte(page, { adresse: '/?seed=5&pause=60000', spieler: 6 });
  await expect(page.getByTestId('weiter')).toBeVisible();
  await expect(page.locator('.handeln')).toContainText(/Bot \d ist am Zug/);
  await expect.poll(async () => (await gespeichert(page))?.stand.aktionen.length ?? 0).toBeGreaterThan(0);
  const vorher = (await gespeichert(page)).stand.aktionen.length;
  await ladeUndSetzeFort(page, 'Runde 1 von 10, 6 Spieler', { meldung: false });
  // Die Bots ziehen weiter, bis der Mensch dran ist.
  await expect(page.locator('[data-testid=ansage], [data-testid=spielen], [data-testid=dialog]').first()).toBeVisible();
  expect((await gespeichert(page)).stand.aktionen.length).toBeGreaterThan(vorher);
  await spieleZuEnde(page, 10);
});

test('„Neue Partie“ verwirft den Stand, „Beenden“ ebenso', async ({ page }) => {
  await starte(page);
  await klickeDurch(page, { runden: 1 });
  await page.goto('/?seed=1&pause=0');
  await expect(page.getByTestId('gespeichert')).toContainText('Runde 2 von 15, 4 Spieler');
  await page.getByTestId('neue-partie').click();
  await page.getByTestId('ja').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  expect(await gespeichert(page)).toBeNull();
  await page.getByTestId('starten').click();
  await expect(page.getByTestId('runde')).toHaveText('Runde 1 von 15');
  await expect.poll(() => gespeichert(page)).not.toBeNull();
  await page.getByTestId('menue').click();
  await page.getByTestId('beenden').click();
  await page.getByTestId('ja').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  expect(await gespeichert(page)).toBeNull();
  await page.reload();
  await expect(page.getByTestId('gespeichert')).toHaveCount(0);
});

test('unlesbarer Spielstand: still verworfen, Hinweis, Neustart möglich', async ({ page }) => {
  await page.goto('/?seed=1&pause=0');
  await page.evaluate((k) => localStorage.setItem(k, '{"stand":{"format":1,"aktio'), SCHLUESSEL);
  await page.reload();
  await expect(page.getByTestId('spielstand-hinweis')).toHaveText('Gespeicherte Partie konnte nicht geladen werden.');
  expect(await gespeichert(page)).toBeNull();
  await page.getByTestId('starten').click();
  await klickeDurch(page, { runden: 1 });
});

test('unpassender Spielstand (illegale Aktion, anderes Format): verworfen beim Fortsetzen bzw. beim Öffnen', async ({ page }) => {
  await starte(page);
  await klickeDurch(page, { runden: 1 });
  // Erst wenn du dran bist, ruht die Partie; sonst überschreibt der nächste Bot-Zug den manipulierten Stand.
  await expect(page.locator('[data-testid=ansage], [data-testid=spielen], [data-testid=dialog]').first()).toBeVisible();
  const echt = await gespeichert(page);
  const manipuliert = structuredClone(echt);
  manipuliert.stand.aktionen[0] = 168;   // Ansage 20 in Runde 1
  await page.evaluate(([k, v]) => localStorage.setItem(k, JSON.stringify(v)), [SCHLUESSEL, manipuliert]);
  await page.goto('/?pause=0');
  await page.getByTestId('fortsetzen').click();
  await expect(page.getByTestId('spielstand-hinweis')).toHaveText('Gespeicherte Partie konnte nicht geladen werden.');
  await expect(page.getByTestId('starten')).toBeVisible();
  expect(await gespeichert(page)).toBeNull();
  // Format 2 erkennt schon die Startseite.
  await page.evaluate(([k, v]) => localStorage.setItem(k, JSON.stringify({ ...v, stand: { ...v.stand, format: 2 } })), [SCHLUESSEL, echt]);
  await page.reload();
  await expect(page.getByTestId('spielstand-hinweis')).toBeVisible();
  await expect(page.getByTestId('gespeichert')).toHaveCount(0);
  await page.getByTestId('starten').click();
  await klickeDurch(page, { runden: 1 });
});

test('mit gesperrtem localStorage läuft das Spiel, nur ohne Fortsetzen', async ({ page }) => {
  await page.addInitScript(() => {
    Object.defineProperty(window, 'localStorage', { get: () => { throw new Error('gesperrt'); } });
  });
  await starte(page);
  expect((await klickeDurch(page, { runden: 2 })).runden).toBe(2);
  await page.reload();
  await expect(page.getByTestId('starten')).toBeVisible();
  await expect(page.getByTestId('gespeichert')).toHaveCount(0);
  await expect(page.getByTestId('spielstand-hinweis')).toHaveCount(0);
});

test('Datenschutz nennt den lokalen Spielstand', async ({ page }) => {
  await page.goto('/');
  await page.getByTestId('seite-datenschutz').click();
  await expect(page.getByTestId('seite')).toContainText('Eine angefangene Partie wird ebenfalls nur lokal in deinem Browser gespeichert');
});
