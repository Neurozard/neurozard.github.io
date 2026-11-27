import { readFileSync } from 'node:fs';
import { expect, klickeDurch, pruefeMasse, starte, test } from './hilfen.mjs';

const hinweis = readFileSync(new URL('../../HINWEIS.md', import.meta.url), 'utf-8').replace(/^#.*$/m, '').trim();

test('eine komplette Partie gegen drei Bots „leicht“', async ({ page, protokoll }) => {
  await starte(page);
  const geprueft = new Set();
  const bilanz = await klickeDurch(page, {
    beiSchritt: async (art) => {
      if (geprueft.has(art)) return;
      geprueft.add(art);
      await pruefeMasse(page);
    },
  });
  expect(bilanz.runden).toBe(15);
  expect(bilanz.karten).toBe(120);
  // Sonderkarten-Entscheidungen im allgemeinen Dialog (Seed 1)
  expect(bilanz.dialoge.length).toBeGreaterThan(0);
  expect(bilanz.gedimmt).toBeGreaterThan(0);
  expect(bilanz.gesperrt).toBeGreaterThan(0);
  console.log(`  Dialoge: ${[...new Set(bilanz.dialoge)].join(' | ')}`);
  await expect(page.getByTestId('spielende')).toContainText('Sieg');
  await page.getByTestId('neu').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  expect(protokoll.anfragen.some((u) => u.endsWith('/wasm/simd/engine.wasm'))).toBe(true);
});

test('eine Runde gegen „schwer“', async ({ page, protokoll }) => {
  await starte(page, { stufe: 'schwer' });
  const bilanz = await klickeDurch(page, { runden: 3 });
  expect(bilanz.runden).toBe(3);
  // belegt zugleich, dass der Mitschnitt die Anfragen des Workers sieht
  expect(protokoll.anfragen.some((u) => u.endsWith('/models/wert006.wznn'))).toBe(true);
});

test('ohne SIMD', async ({ page, protokoll }) => {
  await starte(page, { adresse: '/?seed=3&pause=0&simd=0', stufe: 'mittel' });
  expect((await klickeDurch(page, { runden: 4 })).runden).toBe(4);
  expect(protokoll.anfragen.some((u) => u.endsWith('/wasm/engine.wasm'))).toBe(true);
  expect(protokoll.anfragen.some((u) => u.includes('/simd/'))).toBe(false);
});

test('Anzeige im Tempo, „Weiter“ kürzt ab, Seiten halten an, Beenden führt zum Start', async ({ page }) => {
  await starte(page, { adresse: '/?seed=1&pause=60000' });
  const meldung = page.getByTestId('meldung');
  await expect(page.getByTestId('weiter')).toBeVisible();
  const gesehen = new Set([await meldung.textContent()]);
  for (let i = 0; i < 3 && (await page.getByTestId('weiter').count()); i++) {
    const vorher = await meldung.textContent();
    await page.getByTestId('weiter').click();
    // Weiter zum nächsten Ereignis oder zur eigenen Entscheidung
    await expect.poll(async () => (await meldung.textContent()) !== vorher || !(await page.getByTestId('weiter').count())).toBe(true);
    gesehen.add(await meldung.textContent());
  }
  expect(gesehen.size).toBeGreaterThan(1);
  const stand = await meldung.textContent();
  for (const seite of ['regeln', 'info', 'datenschutz']) {
    await page.getByTestId(`seite-${seite}`).click();
    await expect(page.getByTestId('seite')).toBeVisible();
    await pruefeMasse(page);
    await page.getByTestId('schliessen').click();
  }
  await expect(meldung).toHaveText(stand);
  page.once('dialog', (d) => d.accept());
  await page.getByTestId('beenden').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  // Eine neue Partie läuft sauber an, obwohl die alte mitten im Warten beendet wurde.
  await page.getByTestId('starten').click();
  await expect(page.getByTestId('meldung')).toContainText('Runde 1 von 15');
});

test('Regeln, Info und Datenschutz', async ({ page }) => {
  await page.goto('/');
  await pruefeMasse(page);
  await page.getByTestId('seite-info').click();
  await expect(page.getByTestId('hinweistext')).toHaveText(hinweis);
  await page.getByTestId('schliessen').click();
  await page.getByTestId('seite-regeln').click();
  await expect(page.getByTestId('seite')).toContainText('Hausregel');
  await expect(page.getByTestId('seite')).not.toContainText('Wizard');
  await page.getByTestId('schliessen').click();
  await expect(page.getByTestId('seite')).toHaveCount(0);
});

test('Einstellungen bleiben beim Neuladen erhalten', async ({ page }) => {
  await page.goto('/');
  await page.locator('input[name=spieler][value="6"]').check({ force: true });
  await page.locator('input[name=stufe][value="mittel"]').check({ force: true });
  await page.locator('input[name=tempo][value="schnell"]').check({ force: true });
  await page.reload();
  for (const [name, wert] of [['spieler', '6'], ['stufe', 'mittel'], ['tempo', 'schnell']]) {
    await expect(page.locator(`input[name=${name}][value="${wert}"]`)).toBeChecked();
  }
  expect(await page.evaluate(() => document.cookie)).toBe('');
});

test('gesperrter oder unlesbarer Speicher stört nicht', async ({ page }) => {
  await page.addInitScript(() => {
    Object.defineProperty(window, 'localStorage', { get: () => { throw new Error('gesperrt'); } });
  });
  await starte(page, { stufe: 'leicht' });
  await expect(page.getByTestId('runde')).toBeVisible();
});

test('„leicht“ ist spielbar, während die Modelle noch laden', async ({ context, page }) => {
  let freigeben;
  const sperre = new Promise((r) => { freigeben = r; });
  await context.route('**/models/*.wznn', async (route) => {
    await sperre;
    await route.continue();
  });
  await page.goto('/?seed=1&pause=0');
  await expect(page.getByTestId('modelle').locator('progress')).toBeVisible();
  await page.locator('input[name=stufe][value="schwer"]').check({ force: true });
  await expect(page.getByTestId('starten')).toBeDisabled();
  await page.locator('input[name=stufe][value="leicht"]').check({ force: true });
  await page.getByTestId('starten').click();
  await klickeDurch(page, { runden: 1 });
  const geladen = page.waitForResponse('**/models/wert006.wznn');
  freigeben();
  await (await geladen).finished();
  // Die laufende Partie übersteht das Eintreffen der Modelle.
  expect((await klickeDurch(page, { runden: 3 })).runden).toBe(3);
});

for (const [fall, muster, antwort] of [
  ['Ladefehler', '**/models/gen007.wznn', { status: 404, body: '' }],
  ['falsche Prüfsumme', '**/models/gen007.wznn', { status: 200, body: 'beschädigt' }],
]) {
  test(`${fall}: klare Meldung, „leicht“ bleibt spielbar, neuer Versuch gelingt`, async ({ context, page, protokoll }) => {
    protokoll.erwarteFehler = fall === 'Ladefehler';
    await context.route(muster, (route) => route.fulfill(antwort));
    await page.goto('/?seed=1&pause=0');
    await expect(page.getByTestId('modelle').getByRole('alert')).toContainText('konnten nicht geladen werden');
    await expect(page.getByTestId('modelle')).toContainText(fall === 'Ladefehler' ? 'HTTP 404' : 'SHA-256');
    await page.locator('input[name=stufe][value="mittel"]').check({ force: true });
    await expect(page.getByTestId('starten')).toBeDisabled();
    await context.unroute(muster);
    await page.getByRole('button', { name: 'Erneut versuchen' }).click();
    await expect(page.getByTestId('starten')).toBeEnabled();
    await page.locator('input[name=stufe][value="leicht"]').check({ force: true });
    await page.getByTestId('starten').click();
    await klickeDurch(page, { runden: 1 });
  });
}
