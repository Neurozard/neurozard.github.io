import { expect, test as basis } from '@playwright/test';

// Jeder Test schneidet Anfragen und Konsole mit und verlangt am Ende: nur der eigene Ursprung, kein Favicon-Abruf, keine Fehler.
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
    expect(p.anfragen.filter((u) => new URL(u).pathname === '/favicon.ico'), 'Abruf von favicon.ico').toEqual([]);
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
  await pruefeSchrift(page);
}

// Kein sichtbarer Text unter 12 px, und kein Text ragt aus seiner Karte.
export async function pruefeSchrift(page) {
  const befund = await page.evaluate(() => {
    const klein = [];
    const ragt = [];
    const texte = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
    for (let knoten = texte.nextNode(); knoten; knoten = texte.nextNode()) {
      const el = knoten.parentElement;
      const text = knoten.textContent.trim();
      if (!text || el.closest('noscript, script') || !el.checkVisibility()) continue;
      const groesse = parseFloat(getComputedStyle(el).fontSize);
      if (groesse < 12) klein.push(`${text}: ${groesse} px`);
      const karte = el.closest('.karte');
      if (!karte) continue;
      const rand = karte.getBoundingClientRect();
      const bereich = document.createRange();
      bereich.selectNodeContents(knoten);
      for (const r of bereich.getClientRects()) {
        if (r.left < rand.left - 0.5 || r.right > rand.right + 0.5 || r.top < rand.top - 2 || r.bottom > rand.bottom + 2) {
          ragt.push(`${text} in ${karte.getAttribute('aria-label')} (${Math.round(rand.width)}×${Math.round(rand.height)})`);
        }
      }
    }
    return { klein, ragt };
  });
  expect(befund).toEqual({ klein: [], ragt: [] });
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
      await page.locator('.zahlen button:not(.haupt):enabled').first().click();
      await page.getByTestId('ansagen').click();
      bilanz.ansagen++;
    } else {
      bilanz.gedimmt += await page.locator('.hand .karte.gedimmt').count();
      await page.locator('.hand button.karte:not(.gedimmt)').first().click();
      await page.getByTestId('spielen').click();
      bilanz.karten++;
    }
  }
}

// Der Name des Spiels steht nur in Elementen, die als Hinweis oder Quelle markiert sind (data-zweck="hinweis" | "quelle"):
// nicht im Titel, nicht in Attributen (aria-label, title …), nicht im übrigen Text der Seite. `erwartet`: Zwecke, in denen er
// auf dieser Seite vorkommen muss.
export async function pruefeWortmarke(page, erwartet = []) {
  const befund = await page.evaluate(() => {
    const WORT = 'Wizard';
    const markiert = (el) => el?.closest('[data-zweck="hinweis"], [data-zweck="quelle"]');
    const fremd = [];
    const gefunden = new Set();
    const zwecke = [...document.querySelectorAll('[data-zweck]')].map((el) => el.dataset.zweck);
    if (document.title.includes(WORT)) fremd.push(`Titel: ${document.title}`);
    for (const el of document.querySelectorAll('*')) {
      for (const a of el.attributes) {
        if (a.name !== 'href' && a.value.includes(WORT)) fremd.push(`${el.tagName.toLowerCase()}[${a.name}]: ${a.value}`);
      }
    }
    const texte = document.createTreeWalker(document.documentElement, NodeFilter.SHOW_TEXT);
    for (let k = texte.nextNode(); k; k = texte.nextNode()) {
      if (!k.textContent.includes(WORT)) continue;
      const m = markiert(k.parentElement);
      if (m) gefunden.add(m.dataset.zweck);
      else fremd.push(`${k.parentElement.tagName.toLowerCase()}: ${k.textContent.trim().slice(0, 60)}`);
    }
    return { fremd, gefunden: [...gefunden].sort(), andereZwecke: zwecke.filter((z) => z !== 'hinweis' && z !== 'quelle') };
  });
  expect(befund).toEqual({ fremd: [], gefunden: [...erwartet].sort(), andereZwecke: [] });
}
