// Etappe W5: Eine Wolke-Änderung ist deutlich zu sehen. Gemeldet war, die Wolke ändere die Ansage manchmal nicht (etwa mit einem
// Jongleur in derselben Runde); Regelkern und Schnittstelle rechnen richtig (tests/test_round_cloud.c, tests/test_api.c), aber die
// Anzeige zeigte die Änderung nur kurz: Die Spalte wechselte still von 2 auf 3, und lag der Jongleur im selben Stich, verdrängte
// die Notiz zur Weitergabe die Wolke-Meldung, bevor man selbst am Zug war.
//
// Geprüft wird an jedem eigenen Zug und auf jeder Rundentafel gegen die Ereignisse der Engine (mitgeschnitten am Worker):
// - Spalte und Tafel zeigen „vorher → nachher“ beim Wolke-Gewinner, sonst die einfache Ansage;
// - beim ersten eigenen Zug nach der Änderung steht die Meldung „… hat mit der Wolke gewonnen und erhöht auf 3.“ noch da.
import { readFileSync } from 'node:fs';
import { test, expect, starte, klickeDurch } from './hilfen.mjs';

test.beforeEach(async ({ page }) => {
  await page.addInitScript(() => {
    window.__ereignisse = new Map();
    const W = window.Worker;
    window.Worker = class extends W {
      set onmessage(f) {
        super.onmessage = (e) => {
          for (const x of e.data?.antwort?.ereignisse ?? []) window.__ereignisse.set(x.n, x);
          f(e);
        };
      }
    };
  });
});

// Wolke-Änderung der laufenden (bzw. eben beendeten) Runde aus den Ereignissen, dazu: lag der Jongleur im selben Stich?
// Auf der Rundentafel zählt die Runde bis zu ihrem Ende (der nächste Rundenstart steht schon im Mitschnitt).
async function lage(page, tafel = false) {
  return page.evaluate((tafel) => {
    let ev = [...window.__ereignisse.values()].sort((a, b) => a.n - b.n);
    if (tafel) ev = ev.slice(0, ev.findLastIndex((e) => e.typ === 'rundenende') + 1);
    let wolke = null, ansagen = [], mitJongleur = false, letzterStich = null;
    for (const e of ev) {
      if (e.typ === 'rundenstart') { wolke = null; ansagen = []; mitJongleur = false; }
      if (e.typ === 'ansage') ansagen[e.spieler] = e.wert;
      if (e.typ === 'stich') letzterStich = e;
      if (e.typ === 'wolke') {
        wolke = { n: e.n, spieler: e.spieler, von: e.von ?? e.ansage - e.delta, auf: e.ansage };
        ansagen[e.spieler] = e.ansage;
        mitJongleur = Boolean(letzterStich?.karten.some((k) => k.karte.id === 64) && letzterStich.karten.some((k) => k.karte.id === 65));
      }
    }
    const zellen = (wo) => [...document.querySelectorAll(`${wo} td[data-feld=ansage]`)]
      .sort((a, b) => a.dataset.sitz - b.dataset.sitz).map((td) => td.textContent);
    return {
      wolke, ansagen, mitJongleur,
      spalte: zellen('.block'),
      tafel: zellen('[data-testid=rundenende]'),
      meldung: document.querySelector('[data-testid=meldung]')?.textContent ?? '',
      // passt die Meldung in ihr Feld? (zwei Zeilen auf schmalen Bildschirmen)
      meldungRagt: [...document.querySelectorAll('[data-testid=meldung] > *')].some((m) =>
        m.getBoundingClientRect().height > m.parentElement.getBoundingClientRect().height + 0.5),
      // „2 → 3“ darf nicht abgeschnitten sein
      abgeschnitten: [...document.querySelectorAll('td[data-feld=ansage]')].filter((td) => td.scrollWidth > td.clientWidth + 0.5)
        .map((td) => td.textContent),
    };
  }, tafel);
}

const erwartet = (l, zellen) => zellen.map((_, p) => l.ansagen[p]).map((a, p) => (a === undefined ? '–' : l.wolke?.spieler === p ? `${l.wolke.von} → ${l.wolke.auf}` : String(a)));

// Die Meldung nach einer Wolke: voll („Bot 3 hat mit der Wolke gewonnen und erhöht auf 3.“) oder, nach einer Weitergabe im selben
// Stich, kurz („Wolke: Bot 3 erhöht auf 3.“).
function satz(w, mensch) {
  const [du, er] = w.auf > w.von ? ['erhöhst', 'erhöht'] : ['senkst', 'senkt'];
  return w.spieler === mensch
    ? [`Du hast mit der Wolke gewonnen und ${du} auf ${w.auf}.`, `Wolke: Du ${du} auf ${w.auf}.`]
    : [`Bot ${w.spieler} hat mit der Wolke gewonnen und ${er} auf ${w.auf}.`, `Wolke: Bot ${w.spieler} ${er} auf ${w.auf}.`];
}

// Prüft an jedem Schritt von klickeDurch Spalte, Tafel und Meldung gegen die Ereignisse; zählt in `bilanz`, sammelt in `fehler`.
function pruefer(page, bilanz, fehler) {
  let gemeldet = -1;   // n des zuletzt geprüften Wolke-Ereignisses
  return async (art) => {
    if (art === 'spielende') return;
    const l = await lage(page, art === 'rundenende');
    if (art === 'rundenende') {
      if (l.wolke) bilanz.tafeln++;
      if (JSON.stringify(l.tafel) !== JSON.stringify(erwartet(l, l.tafel))) fehler.push({ art, ...l });
      return;
    }
    if (JSON.stringify(l.spalte) !== JSON.stringify(erwartet(l, l.spalte)) || l.abgeschnitten.length || l.meldungRagt) fehler.push({ art, ...l });
    if (l.wolke && l.wolke.n !== gemeldet) {
      gemeldet = l.wolke.n;
      bilanz.wolken++;
      if (l.mitJongleur) bilanz.mitJongleur++;
      if (satz(l.wolke, 0).some((t) => l.meldung.includes(t))) bilanz.meldungen++;
      else fehler.push({ art, erwartet: satz(l.wolke, 0), ...l });
      bilanz.letzteMeldung = l.meldung;
    }
  };
}

for (const [spieler, seeds] of [[4, [3, 11]], [5, [2, 8]], [3, [5]], [6, [4]]]) {
  test(`Wolke-Änderung sichtbar, ${spieler} Spieler`, async ({ page }) => {
    const bilanz = { wolken: 0, meldungen: 0, mitJongleur: 0, tafeln: 0 };
    for (const seed of seeds) {
      await starte(page, { adresse: `/?seed=${seed}&pause=0`, spieler });
      const fehler = [];
      await klickeDurch(page, { beiSchritt: pruefer(page, bilanz, fehler) });
      expect(fehler.slice(0, 3), `Seed ${seed}`).toEqual([]);
    }
    console.log(`${spieler} Spieler: ${JSON.stringify(bilanz)}`);
    expect(bilanz.wolken).toBeGreaterThan(0);
    expect(bilanz.tafeln).toBeGreaterThan(0);
  });
}

// Der gemeldete Fall: Jongleur und Wolke im selben Stich (4 Spieler, Seed 2, Runde 13; gefunden mit der Engine unter Node).
// Der Spielstand endet direkt nach dem eigenen Zug in diesem Stich; den Rest des Stichs spielen die Bots, Bot 3 gewinnt ihn.
// Nach der Weitergabe ändert Bot 3 seine Ansage; beim nächsten eigenen Zug müssen Weitergabe und Wolke in der Meldung stehen.
test('Jongleur und Wolke im selben Stich: die Änderung bleibt sichtbar', async ({ page }) => {
  const stand = readFileSync(new URL('./daten/wolke-jongleur.json', import.meta.url), 'utf8');
  await page.addInitScript((s) => {
    if (!sessionStorage.getItem('gesetzt')) localStorage.setItem('neurozard.spielstand', s);
    sessionStorage.setItem('gesetzt', '1');
  }, stand.trim());
  await page.goto('/?pause=0');
  await page.getByTestId('fortsetzen').click();
  const bilanz = { wolken: 0, meldungen: 0, mitJongleur: 0, tafeln: 0 };
  const fehler = [];
  const pruefe = pruefer(page, bilanz, fehler);
  await klickeDurch(page, { runden: 1, beiSchritt: pruefe });
  expect(fehler.slice(0, 3)).toEqual([]);
  expect(bilanz).toMatchObject({ wolken: 1, meldungen: 1, mitJongleur: 1, tafeln: 1 });
  expect(bilanz.letzteMeldung).toMatch(/^Du gibst .*, erhältst .*\. Wolke: Bot 3 (erhöht|senkt) auf \d+\.$/);
});
