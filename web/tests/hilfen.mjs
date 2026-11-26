import { expect, test as basis } from '@playwright/test';

// Jeder Test schneidet Anfragen und Konsole mit und verlangt am Ende: nur der eigene Ursprung, keine Fehler.
export const test = basis.extend({
  protokoll: [async ({ context, baseURL }, use) => {
    const p = { anfragen: [], fehler: [], erwarteFehler: false };
    context.on('request', (r) => p.anfragen.push(r.url()));
    context.on('console', (m) => {
      if (m.type() === 'error' || m.type() === 'warning') p.fehler.push(m.text());
    });
    context.on('weberror', (e) => p.fehler.push(String(e.error())));
    await use(p);
    const ursprung = new URL(baseURL).origin;
    expect(p.anfragen.filter((u) => new URL(u).origin !== ursprung), 'Anfragen an fremde Ursprünge').toEqual([]);
    if (!p.erwarteFehler) expect(p.fehler, 'Konsolenfehler').toEqual([]);
  }, { auto: true }],
});

export { expect };

// Breite passt, und alle sichtbaren Bedienelemente sind mindestens 44 × 44 Pixel groß.
export async function pruefeMasse(page) {
  const befund = await page.evaluate(() => {
    const klein = [];
    for (const el of document.querySelectorAll('button, .wahl label')) {
      const r = el.getBoundingClientRect();
      if (r.width === 0) continue;
      if (r.width < 43.5 || r.height < 43.5) klein.push(`${el.textContent || el.getAttribute('aria-label')} ${r.width}×${r.height}`);
    }
    return { klein, ueberbreit: document.documentElement.scrollWidth - document.documentElement.clientWidth };
  });
  expect(befund).toEqual({ klein: [], ueberbreit: 0 });
}

export async function starte(page, { adresse = '/?seed=1&pause=0', spieler = 4, stufe = 'leicht' } = {}) {
  await page.goto(adresse);
  await page.locator(`input[name=spieler][value="${spieler}"]`).check({ force: true });
  await page.locator(`input[name=stufe][value="${stufe}"]`).check({ force: true });
  await page.getByTestId('starten').click();
}

const SCHRITTE = ['spielende', 'rundenende', 'dialog', 'ansage', 'spielen'];

// Klickt die Partie durch und wählt dabei nur, was angeboten wird (immer die erste Möglichkeit).
export async function klickeDurch(page, { runden = Infinity, beiSchritt } = {}) {
  const bilanz = { runden: 0, ansagen: 0, karten: 0, dialoge: [], gesperrt: 0, gedimmt: 0 };
  const irgendeins = page.locator(SCHRITTE.map((s) => `[data-testid="${s}"]`).join(', '));
  for (;;) {
    await irgendeins.first().waitFor({ timeout: 30_000 });
    const art = await page.evaluate((schritte) => schritte.find((s) => document.querySelector(`[data-testid="${s}"]`)), SCHRITTE);
    if (!art) continue;
    await beiSchritt?.(art);
    if (art === 'spielende') return bilanz;
    if (art === 'rundenende') {
      await page.getByTestId('naechste').click();
      if (++bilanz.runden >= runden) return bilanz;
    } else if (art === 'dialog') {
      bilanz.dialoge.push(await page.locator('[data-testid=dialog] h2').textContent());
      await page.getByTestId('option').first().click();
      if (await page.getByTestId('bestaetigen').count()) await page.getByTestId('bestaetigen').click();
    } else if (art === 'ansage') {
      bilanz.gesperrt += await page.getByTestId('gesperrt').count();
      await page.locator('.zahlen button:enabled').first().click();
      await page.getByTestId('ansagen').click();
      bilanz.ansagen++;
    } else {
      bilanz.gedimmt += await page.locator('.hand .karte.gedimmt').count();
      await expect(page.locator('.hand .karte.gedimmt:enabled')).toHaveCount(0);
      await page.locator('.hand button.karte:enabled').first().click();
      await page.getByTestId('spielen').click();
      bilanz.karten++;
    }
  }
}
