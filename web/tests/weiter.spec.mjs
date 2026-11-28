import { expect, test } from './hilfen.mjs';

// „Weiter“ während der Suche der Stufe „schwer“: Vom Klick bis zur nächsten Änderung auf dem Tisch (erstes Bild danach) höchstens
// 150 ms, Median und p95 über 50 Messungen je Tempo. Geklickt wird 100 ms nach dem Start der Suche (Bedenkzeit mindestens 500 ms).
const MESSUNGEN = 50;
const quantil = (a, q) => [...a].sort((x, y) => x - y)[Math.min(a.length - 1, Math.floor(a.length * q))];

for (const tempo of ['langsam', 'normal']) {
  test(`„Weiter“ während der Suche greift sofort (Tempo ${tempo})`, async ({ page }) => {
    await page.addInitScript(() => {
      const m = { offen: null, reaktionen: [], worker: [] };
      window.mess = m;
      const Echt = Worker;
      window.Worker = class extends Echt {
        constructor(...a) {
          super(...a);
          this.addEventListener('message', (e) => {
            if (!m.offen || e.data.id !== m.offen.id) return;
            const r = e.data.antwort;
            if (m.offen.geklickt) m.worker.push({ scheiben: r.scheiben, nachBeeilenMs: r.nachBeeilenMs, dauerMs: r.dauerMs });
            m.offen = null;
          });
        }

        postMessage(nachricht, ...rest) {
          if (nachricht?.typ === 'botStep') m.offen = { id: nachricht.id, start: performance.now(), geklickt: false };
          super.postMessage(nachricht, ...rest);
        }
      };
      document.addEventListener('click', (e) => {
        if (!e.target.closest?.('[data-testid=weiter]') || !m.offen) return;
        m.offen.geklickt = true;
        const t = performance.now();
        const beobachter = new MutationObserver(() => {
          beobachter.disconnect();
          requestAnimationFrame(() => m.reaktionen.push(performance.now() - t));
        });
        beobachter.observe(document.body, { subtree: true, childList: true, characterData: true });
      }, true);
    });
    await page.goto('/?seed=5');
    await page.locator('input[name=spieler][value="4"]').check({ force: true });
    await page.locator('input[name=stufe][value="schwer"]').check({ force: true });
    await page.locator(`input[name=tempo][value="${tempo}"]`).check({ force: true });
    await expect(page.getByText('Alle Stufen sind bereit.')).toBeVisible();
    await page.getByTestId('starten').click();
    const SCHRITTE = ['spielende', 'rundenende', 'dialog', 'ansage', 'spielen'];
    let gemessen = 0;
    while (gemessen < MESSUNGEN) {
      const lage = await (await page.waitForFunction((schritte) => {
        const m = window.mess;
        if (m.offen && !m.offen.geklickt && performance.now() - m.offen.start > 100 && document.querySelector('[data-testid=weiter]')) {
          return 'suche';
        }
        return schritte.find((s) => document.querySelector(`[data-testid="${s}"]`)) ?? false;
      }, SCHRITTE, { timeout: 30_000, polling: 5 })).jsonValue();
      if (lage === 'spielende') break;
      if (lage === 'suche') {
        await page.getByTestId('weiter').click();
        gemessen++;
        await page.waitForFunction((n) => window.mess.reaktionen.length >= n, gemessen);
      } else if (lage === 'rundenende') {
        await page.getByTestId('naechste').click();
      } else if (lage === 'dialog') {
        await page.getByTestId('option').first().click();
        if (await page.getByTestId('bestaetigen').count()) await page.getByTestId('bestaetigen').click();
      } else if (lage === 'ansage') {
        await page.locator('.zahlen button:not(.haupt):enabled').first().click();
        await page.getByTestId('ansagen').click();
      } else {
        await page.locator('.hand button.karte:not(.gedimmt)').first().click();
        await page.getByTestId('spielen').click();
      }
    }
    const { reaktionen, worker } = await page.evaluate(() => window.mess);
    const median = quantil(reaktionen, 0.5);
    const p95 = quantil(reaktionen, 0.95);
    const nachBeeilen = worker.map((w) => w.nachBeeilenMs).filter((x) => x !== undefined);
    console.log(`  Tempo ${tempo}: ${reaktionen.length} Messungen, Klick bis Anzeige Median ${median.toFixed(1)} ms, p95 ${p95.toFixed(1)} ms, `
      + `max ${Math.max(...reaktionen).toFixed(1)} ms; im Worker nach „beeilen“ Median ${quantil(nachBeeilen, 0.5).toFixed(1)} ms, `
      + `p95 ${quantil(nachBeeilen, 0.95).toFixed(1)} ms (${nachBeeilen.length})`);
    expect(reaktionen.length).toBe(MESSUNGEN);
    expect(median).toBeLessThanOrEqual(150);
    expect(p95).toBeLessThanOrEqual(150);
  });
}
