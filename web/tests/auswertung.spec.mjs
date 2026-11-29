import { readFileSync } from 'node:fs';
import { expect, pruefeSchrift, pruefeWortmarke, test } from './hilfen.mjs';

const HINWEIS = readFileSync(new URL('../../HINWEIS.md', import.meta.url), 'utf-8').replace(/^#.*$/m, '').trim();

const DIAGRAMME = { lernkurve: 2, wertnetz: 1, tuersteher: 4, liga: 4, ansagen: 8 };

const INHALT = ['Die drei Stufen', 'Begriffe', 'Was gemessen wurde', 'Lernkurve des Policy-Netzes', 'Wertnetz', 'Türsteher', 'Liga',
  'Ansagegenauigkeit'];

async function pruefeSeite(page) {
  await expect(page.getByRole('heading', { level: 1 })).toHaveText('Wie die KI gelernt hat');
  // Inhaltsverzeichnis oben: jeder Eintrag führt zu seiner Überschrift.
  const inhalt = page.getByRole('navigation', { name: 'Inhalt' });
  await expect(inhalt.getByRole('link')).toHaveText(INHALT);
  for (const link of await inhalt.getByRole('link').all()) {
    const ziel = (await link.getAttribute('href')).slice(1);
    await expect(page.locator(`h2[id="${ziel}"]`)).toHaveText(await link.textContent());
  }
  await inhalt.getByRole('link', { name: 'Liga' }).click();
  await expect(page).toHaveURL(/#liga$/);
  await expect.poll(() => page.locator('#liga').evaluate((e) => Math.round(e.getBoundingClientRect().top))).toBeLessThan(20);
  // Begriffe eingeklappt; ein Tipp auf den Begriff zeigt die Erklärung.
  const begriffe = page.locator('.begriffe details');
  await expect(begriffe).toHaveCount(5);
  for (const d of await begriffe.all()) {
    await expect(d.locator('p')).toBeHidden();
    await d.locator('summary').click();
    await expect(d.locator('p')).toBeVisible();
  }
  for (const [name, anzahl] of Object.entries(DIAGRAMME)) {
    const figur = page.getByTestId(`diagramm-${name}`);
    await expect(figur.locator('svg.diagramm')).toHaveCount(anzahl);
    for (const svg of await figur.locator('svg.diagramm').all()) {
      await expect(svg).toBeVisible();
      const { width, height } = await svg.boundingBox();
      expect(width).toBeGreaterThanOrEqual(300);
      expect(height).toBeGreaterThan(150);
      // Keine Beschriftung ragt aus ihrem Diagramm.
      expect(await svg.evaluate((s) => {
        const rand = s.getBoundingClientRect();
        return [...s.querySelectorAll('text')].filter((t) => {
          const r = t.getBoundingClientRect();
          return r.left < rand.left - 0.5 || r.right > rand.right + 0.5 || r.top < rand.top - 0.5 || r.bottom > rand.bottom + 0.5;
        }).map((t) => t.textContent);
      })).toEqual([]);
    }
    await expect(figur.locator('figcaption')).toBeVisible();
    const tabelle = figur.locator('table');
    await expect(tabelle).toBeHidden();
    await figur.locator('summary').click();
    await expect(tabelle).toBeVisible();
  }
  // Auch mit offenen Tabellen wird die Seite nicht breiter als der Bildschirm.
  expect(await page.evaluate(() => document.documentElement.scrollWidth - document.documentElement.clientWidth)).toBe(0);
  await expect(page.getByText('Alle Diagramme sind aus eigenen Messdaten erzeugt.')).toBeVisible();
  const fuss = page.locator('footer');
  expect(await fuss.getByTestId('hinweistext').textContent()).toBe(HINWEIS);
  await expect(fuss.getByTestId('hinweistext')).toBeVisible();
  await pruefeWortmarke(page, ['hinweis']);
  await expect(fuss.getByRole('link')).toHaveText(['Zum Spiel', 'Info', 'Datenschutz']);
  for (const link of await page.getByRole('link').all()) {
    const { width, height } = await link.boundingBox();
    expect(Math.min(width, height)).toBeGreaterThanOrEqual(43.5);
  }
}

for (const [name, inhalt] of [['Info', 'Wer dahintersteht'], ['Datenschutz', 'localStorage']]) {
  test(`die Fußzeile der Auswertung öffnet „${name}“ direkt`, async ({ page }) => {
    await page.goto('/auswertung/');
    await page.locator('footer').getByRole('link', { name }).click();
    const dialog = page.getByRole('dialog', { name });
    await expect(dialog).toBeVisible();
    await expect(dialog).toContainText(inhalt);
    await expect(page).toHaveURL('/');
    await page.getByTestId('schliessen').click();
    await expect(dialog).toHaveCount(0);
    await expect(page.getByTestId('starten')).toBeVisible();
    await page.goBack();
    await expect(page).toHaveURL('/auswertung/');
  });
}

test('Auswertung: Diagramme, Zusammenfassungen und Tabellen', async ({ page }) => {
  await page.goto('/auswertung/');
  await pruefeSeite(page);
  await pruefeSchrift(page);
});

test.describe('ohne JavaScript', () => {
  test.use({ javaScriptEnabled: false });
  test('die Auswertung ist vollständig lesbar', async ({ page }) => {
    await page.goto('/auswertung/');
    await pruefeSeite(page);
  });
});

test('Start führt zur Auswertung und zurück', async ({ page }) => {
  await page.goto('/');
  await expect(page.getByText('Alle Stufen sind bereit.')).toBeVisible();
  await page.getByRole('link', { name: 'Auswertung: Wie die KI gelernt hat' }).click();
  await expect(page).toHaveURL('/auswertung/');
  await page.getByRole('link', { name: 'Zum Spiel' }).first().click();
  await expect(page.getByTestId('starten')).toBeVisible();
});

test('Info öffnet die Auswertung in einem neuen Tab', async ({ page, context }) => {
  await page.goto('/');
  await expect(page.getByText('Alle Stufen sind bereit.')).toBeVisible();
  await page.getByTestId('seite-info').click();
  const [neu] = await Promise.all([
    context.waitForEvent('page'),
    page.getByTestId('seite').getByRole('link', { name: 'Auswertung: Wie die KI gelernt hat' }).click(),
  ]);
  await expect(neu.getByRole('heading', { level: 1 })).toHaveText('Wie die KI gelernt hat');
  await expect(page.getByTestId('seite')).toBeVisible();
});
