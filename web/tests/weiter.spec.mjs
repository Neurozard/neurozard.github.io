import { expect, test } from './hilfen.mjs';

// „Weiter“ während der Suche der Stufe „schwer“: Vom Klick bis zur nächsten Änderung auf dem Tisch (erstes Bild danach) höchstens
// 150 ms, Median und p95 über 50 Messungen. Geklickt wird 100 ms nach dem Start der Suche (Bedenkzeit mindestens 500 ms) oder
// sofort (Verzug 0): Die Seite klickt selbst, gleich nachdem der botStep an den Worker gegangen ist; „beeilen“ kommt dann vor der
// ersten Scheibe an, und der Worker rechnet die Untergrenze von 150 Welten erst noch. Gewertet werden nur Züge, bei denen der Bot
// wirklich gesucht hat (Antwort mit Scheiben).
const MESSUNGEN = 50;
const quantil = (a, q) => [...a].sort((x, y) => x - y)[Math.min(a.length - 1, Math.floor(a.length * q))];

for (const [tempo, verzug] of [['langsam', 100], ['normal', 100], ['normal', 0]]) {
  test(`„Weiter“ während der Suche greift sofort (Tempo ${tempo}, Klick nach ${verzug} ms)`, async ({ page }) => {
    await page.addInitScript((sofort) => {
      // Je Klick: Reaktionszeit und Antwort des Workers auf den botStep, der beim Klick lief.
      const m = { offen: null, klicks: [] };
      window.mess = m;
      const Echt = Worker;
      window.Worker = class extends Echt {
        constructor(...a) {
          super(...a);
          this.addEventListener('message', (e) => {
            if (!m.offen || e.data.id !== m.offen.id) return;
            const r = e.data.antwort;
            if (m.offen.klick) Object.assign(m.offen.klick, { scheiben: r.scheiben, nachBeeilenMs: r.nachBeeilenMs });
            m.offen = null;
          });
        }

        postMessage(nachricht, ...rest) {
          if (nachricht?.typ === 'botStep') m.offen = { id: nachricht.id, start: performance.now(), klick: null };
          super.postMessage(nachricht, ...rest);
          if (sofort && nachricht?.typ === 'botStep') document.querySelector('[data-testid=weiter]')?.click();
        }
      };
      document.addEventListener('click', (e) => {
        if (!e.target.closest?.('[data-testid=weiter]')) return;
        const klick = { ms: null, scheiben: null, nachBeeilenMs: undefined };
        m.klicks.push(klick);
        if (!m.offen) {
          klick.scheiben = 0;   // der Zug war schon fertig
          klick.ms = 0;
          return;
        }
        m.offen.klick = klick;
        const t = performance.now();
        const beobachter = new MutationObserver(() => {
          beobachter.disconnect();
          requestAnimationFrame(() => { klick.ms = performance.now() - t; });
        });
        beobachter.observe(document.body, { subtree: true, childList: true, characterData: true });
      }, true);
    }, verzug === 0);
    await page.goto('/?seed=5');
    await page.locator('input[name=spieler][value="4"]').check({ force: true });
    await page.locator('input[name=stufe][value="schwer"]').check({ force: true });
    await page.locator(`input[name=tempo][value="${tempo}"]`).check({ force: true });
    await expect(page.getByText('Alle Stufen sind bereit.')).toBeVisible();
    await page.getByTestId('starten').click();
    const SCHRITTE = ['spielende', 'rundenende', 'dialog', 'ansage', 'spielen'];
    const gesucht = () => page.evaluate(() => window.mess.klicks.filter((k) => k.ms !== null && k.scheiben > 0).length);
    while ((await gesucht()) < MESSUNGEN) {
      const lage = await (await page.waitForFunction(([schritte, warte]) => {
        const m = window.mess;
        if (m.offen && !m.offen.klick && warte > 0 && performance.now() - m.offen.start >= warte
          && document.querySelector('[data-testid=weiter]')) return 'suche';
        // Verzug 0: Die Seite hat selbst geklickt; warten, bis der Zug da ist.
        if (m.offen) return false;
        return schritte.find((s) => document.querySelector(`[data-testid="${s}"]`)) ?? false;
      }, [SCHRITTE, verzug], { timeout: 30_000, polling: 5 })).jsonValue();
      if (lage === 'spielende') break;
      if (lage === 'suche') {
        await page.getByTestId('weiter').click();
        // fertig, wenn die Anzeige reagiert hat und die Antwort des Workers da ist
        await page.waitForFunction(() => {
          const k = window.mess.klicks.at(-1);
          return k && k.ms !== null && k.scheiben !== null;
        });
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
    const klicks = (await page.evaluate(() => window.mess.klicks)).filter((k) => k.ms !== null && k.scheiben > 0);
    const reaktionen = klicks.map((k) => k.ms);
    const nachBeeilen = klicks.map((k) => k.nachBeeilenMs).filter((x) => x !== undefined);
    const median = quantil(reaktionen, 0.5);
    const p95 = quantil(reaktionen, 0.95);
    console.log(`  Tempo ${tempo}, Klick nach ${verzug} ms: ${reaktionen.length} Messungen, Klick bis Anzeige Median ${median.toFixed(1)} ms, `
      + `p95 ${p95.toFixed(1)} ms, max ${Math.max(...reaktionen).toFixed(1)} ms; im Worker nach „beeilen“ Median `
      + `${quantil(nachBeeilen, 0.5).toFixed(1)} ms, p95 ${quantil(nachBeeilen, 0.95).toFixed(1)} ms (${nachBeeilen.length})`);
    expect(reaktionen.length).toBeGreaterThanOrEqual(MESSUNGEN);
    expect(median).toBeLessThanOrEqual(150);
    expect(p95).toBeLessThanOrEqual(150);
  });
}
