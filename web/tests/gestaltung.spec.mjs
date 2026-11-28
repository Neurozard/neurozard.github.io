// Abnahme der Gestaltung (W4c-3): Tisch in genau einer Fensterhöhe, Kontraste, Endstand als Zertifikat, Bedienung.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { expect, klickeDurch, pruefeMasse, pruefeSchrift, starte, test } from './hilfen.mjs';
import { zeichenDerSchrift } from './schrift.mjs';

const GOLD = 'rgb(194, 155, 75)';
const telefon = (width, height) => ({ viewport: { width, height } });

async function spieleBis(page, bedingung) {
  const halt = new Error('halt');
  await expect(klickeDurch(page, {
    beiSchritt: async (art) => {
      if (await bedingung(art)) throw halt;
    },
  })).rejects.toBe(halt);
}

// --- 1. Tisch --------------------------------------------------------------------------------------------------------

// Prüft nach jedem Neuzeichnen: kein Scrollen, nichts abgeschnitten, Hand und Aktion sichtbar, feste Bereiche unbewegt.
function waechter() {
  window.waechter = { befunde: new Set(), lagen: {}, phasen: new Set(), mess: 0 };
  const w = window.waechter;
  const melde = (text) => w.befunde.add(text);
  const rechteck = (el) => el.getBoundingClientRect();
  const innen = (r, a) => r.left >= a.left - 0.5 && r.right <= a.right + 0.5 && r.top >= a.top - 0.5 && r.bottom <= a.bottom + 0.5;
  const pruefe = () => {
    const tisch = document.querySelector('.tisch');
    const tafel = document.querySelector('.rundenblatt');
    if (!tisch && !tafel) return;
    const fenster = { left: 0, top: 0, right: innerWidth, bottom: innerHeight };
    const s = document.scrollingElement;
    const runde = document.querySelector('[data-testid=runde]')?.textContent;
    const phase = tafel ? 'rundentafel' : ['dialog', 'ansage', 'spielen', 'weiter'].find((p) => document.querySelector(`[data-testid="${p}"]`));
    if (s.scrollHeight > innerHeight || s.scrollWidth > innerWidth) melde(`${phase}: Seite ${s.scrollWidth}×${s.scrollHeight}`);
    if (tafel) {
      w.phasen.add(phase);
      for (const k of tafel.querySelectorAll('button, tr, h2')) if (!innen(rechteck(k), fenster)) melde(`Rundentafel: ${k.textContent} außerhalb`);
      return;
    }
    if (!phase) return;
    w.phasen.add(phase);
    w.mess++;
    // Feste Bereiche stehen in jeder Phase an derselben Stelle.
    const ansagt = tisch.classList.contains('ansagt');
    for (const name of ['status', 'mitte', 'meldung', 'handeln', 'hand']) {
      const r = rechteck(tisch.querySelector(`.${name}`));
      if (!innen(r, fenster)) melde(`${phase}: .${name} ragt aus dem Fenster`);
      // Während der Ansage reicht das Feld über die Meldung; sein unterer Rand bleibt.
      if (ansagt && name === 'handeln') continue;
      const lage = [r.x, r.y, r.width, r.height].map(Math.round).join(' ');
      // Die Statuszeile steht die ganze Partie. Hand und Aktion stehen je Runde, hochkant auch Block und Meldung.
      const jeRunde = ['handeln', 'hand'].includes(name) || (name !== 'status' && innerHeight > innerWidth);
      const schluessel = jeRunde ? `${name} ${runde}` : name;
      w.lagen[schluessel] ??= lage;
      if (w.lagen[schluessel] !== lage) melde(`${phase}: .${name} springt von ${w.lagen[schluessel]} auf ${lage}`);
    }
    const ansage = tisch.querySelector('.ansage');
    if (ansage && rechteck(ansage).top < rechteck(tisch.querySelector('.meldung')).top - 0.5) {
      melde(`${runde}: Ansage reicht in den Block`);
    }
    // Hochkant liegt die Hand am unteren Rand, der freie Platz zwischen Block und Meldung.
    if (innerHeight > innerWidth) {
      if (Math.abs(rechteck(tisch.querySelector('.hand')).bottom - innerHeight) > 1) melde(`${runde}: Hand nicht am unteren Rand`);
      const karten = [...tisch.querySelectorAll('.hand button')];
      const unterste = Math.max(...karten.map((k) => rechteck(k).bottom));
      if (karten.length && !karten.some((k) => k.getAnimations().length) && unterste < innerHeight - 14) {
        melde(`${runde}: ${Math.round(innerHeight - unterste)} px unter der Hand`);
      }
    }
    const entscheidet = tisch.classList.contains('entscheidet');
    for (const el of tisch.querySelectorAll(entscheidet ? '.status, .entscheidung, .hand' : '.status, .mitte, .meldung, .handeln, .hand')) {
      if (el.scrollHeight > el.clientHeight + 1 || el.scrollWidth > el.clientWidth + 1) {
        melde(`${phase} (${runde}): .${el.className} abgeschnitten ${el.scrollWidth}×${el.scrollHeight} in ${el.clientWidth}×${el.clientHeight}`);
      }
    }
    for (const el of tisch.querySelectorAll('.block th, .block td')) {
      if (el.scrollWidth > el.clientWidth + 1) melde(`Block: „${el.textContent}“ zu breit`);
    }
    // Jede Handkarte und jeder Knopf der Aktion: ganz im Fenster, mindestens 44 × 44 und von nichts verdeckt.
    const hand = rechteck(tisch.querySelector('.hand'));
    const knoepfe = tisch.querySelectorAll(entscheidet ? '.hand button, .entscheidung button' : '.hand button, .handeln button, .status button');
    for (const k of knoepfe) {
      const r = rechteck(k);
      const name = k.getAttribute('aria-label') ?? k.textContent;
      if (!innen(r, fenster) || (k.closest('.hand') && !innen(r, hand))) melde(`${phase} (${runde}): ${name} nicht ganz sichtbar`);
      if (r.width < 43.5 || r.height < 43.5) melde(`${phase} (${runde}): ${name} ist ${r.width}×${r.height}`);
      if (document.querySelector('dialog[open]') || k.getAnimations().length) continue;
      const oben = document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2);
      if (!k.contains(oben)) melde(`${phase} (${runde}): ${name} ist verdeckt`);
    }
    // Der Hauptknopf der Aktion steht in jeder Phase auf derselben Höhe.
    const haupt = tisch.querySelector('[data-testid=spielen], [data-testid=ansagen], [data-testid=weiter]');
    if (haupt) {
      const unten = Math.round(rechteck(haupt).bottom);
      const schluessel = `haupt ${runde}`;
      w.lagen[schluessel] ??= unten;
      if (Math.abs(w.lagen[schluessel] - unten) > 1) melde(`${phase}: Hauptknopf springt von ${w.lagen[schluessel]} auf ${unten}`);
    }
  };
  new MutationObserver(pruefe).observe(document, { subtree: true, childList: true, characterData: true, attributes: true });
}

const FAELLE = [[360, 800], [412, 915], [800, 360], [360, 680]].flatMap(([b, h]) => [3, 6].map((n) => [b, h, n]));
for (const [breite, hoehe, spieler] of FAELLE) {
  test.describe(`Tisch ${breite}×${hoehe}`, () => {
    test.use(telefon(breite, hoehe));
    test(`${spieler} Spieler: alles sichtbar, nichts scrollt oder springt`, async ({ page }) => {
      await page.addInitScript(waechter);
      await starte(page, { spieler });
      // Bei jeder Entscheidung zusätzlich: Schrift mindestens 12 px, kein Text ragt aus seiner Karte.
      expect((await klickeDurch(page, { beiSchritt: () => pruefeSchrift(page) })).runden).toBe(spieler === 3 ? 20 : 10);
      const w = await page.evaluate(() => ({ befunde: [...window.waechter.befunde], phasen: [...window.waechter.phasen], mess: window.waechter.mess }));
      expect(w.befunde.slice(0, 20)).toEqual([]);
      expect(w.phasen.sort()).toEqual(['ansage', 'dialog', 'rundentafel', 'spielen', 'weiter']);
      expect(w.mess).toBeGreaterThan(200);
    });
  });
}

// --- 2. Kontraste ----------------------------------------------------------------------------------------------------

// Sammelt jedes sichtbare Paar aus Textfarbe und Hintergrund, auch in den Diagrammen.
function sammler() {
  window.paare = new Map();
  window.slab = new Set();
  const farbe = (css) => {
    const m = css.match(/^rgba?\(([^)]+)\)$/);
    if (!m) throw new Error(`Farbe ${css}`);
    const [r, g, b, a = 1] = m[1].split(/[ ,/]+/).filter(Boolean).map(Number);
    return [r, g, b, a];
  };
  window.sammle = () => {
    // Während die Seite noch lädt, gelten die Stile nicht.
    if (document.readyState !== 'complete') return;
    const texte = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
    for (let knoten = texte.nextNode(); knoten; knoten = texte.nextNode()) {
      const el = knoten.parentElement;
      const text = knoten.textContent.trim();
      if (!text || el.closest('noscript, script, title') || !el.checkVisibility({ visibilityProperty: true })) continue;
      const stil = getComputedStyle(el);
      const vorne = farbe(el.ownerSVGElement ? stil.fill : stil.color);
      let grund = null;
      for (let e = el; e; e = e.parentElement) {
        const s = getComputedStyle(e);
        if (Number(s.opacity) !== 1 && !e.getAnimations().length) throw new Error(`Deckkraft bei „${text}“`);
        if (s.filter !== 'none') throw new Error(`Filter bei „${text}“`);
        const h = farbe(s.backgroundColor);
        if (!grund && h[3] !== 0) {
          if (h[3] !== 1) throw new Error(`Durchscheinender Grund bei „${text}“`);
          grund = h;
        }
      }
      grund ??= farbe(getComputedStyle(document.body).backgroundColor);
      const groesse = parseFloat(stil.fontSize);
      const gross = !el.ownerSVGElement && (groesse >= 24 || (groesse >= 18.66 && Number(stil.fontWeight) >= 700));
      if (vorne[3] !== 1) throw new Error(`Durchscheinende Schrift bei „${text}“`);
      const hex = (c) => `#${c.slice(0, 3).map((x) => x.toString(16).padStart(2, '0')).join('').toUpperCase()}`;
      const schluessel = `${hex(vorne)} ${hex(grund)} ${gross ? 'groß' : 'klein'}`;
      if (!window.paare.has(schluessel)) window.paare.set(schluessel, text.slice(0, 40));
      if (stil.fontFamily.startsWith('"Roboto Slab"')) for (const z of text) window.slab.add(z);
    }
  };
  new MutationObserver(() => window.sammle()).observe(document, { subtree: true, childList: true, characterData: true, attributes: true });
}

const helligkeit = (hex) => [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16) / 255)
  .map((x) => (x <= 0.04045 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4))
  .reduce((summe, x, i) => summe + x * [0.2126, 0.7152, 0.0722][i], 0);
const verhaeltnis = (a, b) => {
  const [hell, dunkel] = [helligkeit(a), helligkeit(b)].sort((x, y) => y - x);
  return (hell + 0.05) / (dunkel + 0.05);
};

test('Kontraste aller Text- und Hintergrundfarben; Gold ist nie Textfarbe', async ({ context, page }) => {
  await context.addInitScript(sammler);
  const paare = new Map();
  const slab = new Set();
  const ernte = async (wo) => {
    const r = await page.evaluate(() => {
      window.sammle();
      return { paare: [...window.paare], slab: [...window.slab] };
    });
    for (const [k, beispiel] of r.paare) if (!paare.has(k)) paare.set(k, `${wo}: ${beispiel}`);
    for (const z of r.slab) slab.add(z);
  };

  // Ladefehler, Start, Seiten
  await context.route('**/models/gen007-*.wznn', (route) => route.fulfill({ status: 200, body: 'beschädigt' }));
  await page.goto('/?seed=1&pause=0');
  await page.getByRole('alert').waitFor();
  await ernte('Start mit Ladefehler');
  await context.unroute('**/models/gen007-*.wznn');
  await page.reload();
  await page.getByText('Alle Stufen sind bereit.').waitFor();
  await ernte('Start');
  for (const seite of ['regeln', 'info', 'datenschutz']) {
    await page.getByTestId(`seite-${seite}`).click();
    await ernte(seite);
    await page.getByTestId('schliessen').click();
  }
  await page.goto('/auswertung/');
  for (const s of await page.locator('summary').all()) await s.click();
  await ernte('Auswertung');

  // Ganze Partien mit allen Fenstern; die Partie zu dritt bringt die Sonderkarten-Entscheidungen.
  for (const spieler of [4, 3]) {
    await starte(page, { spieler });
    const gezeigt = new Set();
    await klickeDurch(page, {
      beiSchritt: async (art) => {
        if (art !== 'spielen' || (await page.getByTestId('letzter').isDisabled()) || gezeigt.has(art)) return;
        gezeigt.add(art);
        await page.getByTestId('letzter').click();
        await ernte('Letzter Stich');
        await page.getByTestId('zu').click();
        await page.locator('.block .ablage .karte, .stapel').first().click();
        await ernte('Kartenregel');
        await page.getByTestId('zu').click();
        await page.getByTestId('menue').click();
        await ernte('Menü');
        await page.getByTestId('beenden').click();
        await ernte('Rückfrage');
        await page.getByTestId('nein').click();
      },
    });
    await ernte(`Partie zu ${spieler}`);
  }
  // Gesperrte Zahl und markierte Karte
  await starte(page);
  await spieleBis(page, async (art) => art === 'ansage' && (await page.getByTestId('gesperrt').count()) > 0);
  await ernte('Gesperrte Ansage');
  await page.locator('.zahlen button:not(.haupt):enabled').first().click();
  await ernte('Gewählte Ansage');
  await page.goto('/?pause=0');
  await ernte('Start mit angefangener Partie');

  const zeilen = [...paare].map(([schluessel, beispiel]) => {
    const [text, grund, art] = schluessel.split(' ');
    return { text, grund, art, wert: verhaeltnis(text, grund), soll: art === 'groß' ? 3 : 4.5, beispiel };
  }).sort((a, b) => a.wert - b.wert);
  const tabelle = ['| Text | Grund | Schrift | Kontrast | Soll | Beispiel |', '|---|---|---|---|---|---|',
    ...zeilen.map((z) => `| ${z.text} | ${z.grund} | ${z.art} | ${z.wert.toFixed(2)} : 1 | ${z.soll} | ${z.beispiel.replaceAll('|', '/')} |`)].join('\n');
  const ordner = fileURLToPath(new URL('../test-results/', import.meta.url));
  mkdirSync(ordner, { recursive: true });
  writeFileSync(`${ordner}kontrast.md`, `${tabelle}\n`);
  await test.info().attach('kontrast', { body: tabelle, contentType: 'text/markdown' });

  expect(zeilen.length).toBeGreaterThan(10);
  expect(zeilen.filter((z) => z.wert < z.soll)).toEqual([]);
  expect(zeilen.filter((z) => z.text === '#C29B4B')).toEqual([]);

  const schrift = zeichenDerSchrift(fileURLToPath(new URL('../dist/schrift/RobotoSlab-Bold.woff2', import.meta.url)));
  expect(slab.size).toBeGreaterThan(30);
  expect([...slab].filter((z) => !schrift.has(z.codePointAt(0))), 'Zeichen fehlen in Roboto Slab').toEqual([]);
  expect(await page.evaluate(() => document.fonts.load('700 18px "Roboto Slab"').then((f) => f.length))).toBe(1);
});

test('im Stil setzt nichts Gold als Textfarbe', () => {
  for (const f of ['stil.css', 'auswertung.css']) {
    const css = readFileSync(new URL(`../src/${f}`, import.meta.url), 'utf-8');
    expect(css.match(/(?<![-\w])(color|fill)\s*:\s*(var\(--(gold|karte-gelb)\)|#c29b4b)/gi), f).toBeNull();
  }
});

// --- 3. Zertifikat ---------------------------------------------------------------------------------------------------

// Setzt Punkte und Sieger des Endstands, damit jeder Ausgang sicher vorkommt.
function faelsche(punkte) {
  const Echt = Worker;
  window.Worker = class extends Echt {
    set onmessage(f) {
      super.onmessage = (e) => {
        const r = e.data.antwort;
        if (r?.spielende && 'punkte' in r) {
          r.punkte = punkte;
          r.sieger = punkte.flatMap((x, i) => (x === Math.max(...punkte) ? [i] : []));
        }
        f(e);
      };
    }
  };
}

const AUSGAENGE = [
  ['Sieg', 'mittel', [1230, 200, 90, -40, 90, -310], 'Du hast Taktiker (mittel) besiegt – Platz 1 von 6.', ['1.', '2.', '3.', '3.', '5.', '6.'], true],
  ['geteilter Platz', 'mittel', [200, 200, 90, 90, -40, -40], 'Geteilter 1. Platz gegen Taktiker (mittel).', ['1.', '1.', '3.', '3.', '5.', '5.'], true],
  ['Niederlage', 'leicht', [90, 200, 130, -40, 20, -1310], 'Platz 3 von 6 gegen Lehrling (leicht).', ['1.', '2.', '3.', '4.', '5.', '6.'], false],
];
for (const [breite, hoehe] of [[360, 800], [412, 915], [800, 360]]) {
  test.describe(`Zertifikat ${breite}×${hoehe}`, () => {
    test.use(telefon(breite, hoehe));
    for (const [fall, stufe, punkte, satz, plaetze, sieg] of AUSGAENGE) {
      test(`${fall}: alle Angaben ohne Scrollen sichtbar`, async ({ page }) => {
        await page.addInitScript(faelsche, punkte);
        await starte(page, { spieler: 6, stufe });
        await klickeDurch(page);
        const blatt = page.getByTestId('spielende');
        await expect(page.getByTestId('ergebnis')).toHaveText(satz);
        await expect(blatt.locator('tbody tr td:first-child')).toHaveText(plaetze);
        await expect(blatt.locator('tbody tr')).toHaveCount(6);
        const datum = await page.evaluate(() => new Date().toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric' }));
        const CHARAKTER = { leicht: 'Lehrling', mittel: 'Taktiker' };
        await expect(blatt.locator('dd')).toHaveText([`5 × ${CHARAKTER[stufe]} (${stufe})`, '6', '10', datum]);
        const pflicht = [blatt.locator('.z-name'), page.getByTestId('ergebnis'), blatt.locator('tbody tr'), blatt.locator('dd'),
          blatt.getByText(stufe === 'leicht' ? 'Neurozard · ohne neuronales Netz' : 'Neurozard · Modell spezialist-v1'),
          blatt.getByText('neurozard.github.io'), blatt];
        expect(await page.evaluate(() => scrollY)).toBe(0);
        for (const ort of pflicht) {
          expect(await ort.count()).toBeGreaterThan(0);
          for (const el of await ort.all()) await expect(el).toBeInViewport({ ratio: 1 });
        }
        expect(await blatt.evaluate((b) => b.scrollHeight <= b.clientHeight && b.scrollWidth <= b.clientWidth)).toBe(true);
        expect(await blatt.evaluate((b) => getComputedStyle(b).borderTopColor) === GOLD).toBe(sieg);
        expect(await blatt.textContent()).not.toMatch(/[★☆✓✔*]/);
        await pruefeMasse(page);
        if (fall === 'Sieg') {
          // Gleiche Spielerzahl und Gegner, ohne Umweg über den Start
          await page.getByTestId('neu').click();
          await expect(page.getByTestId('runde')).toHaveText('Runde 1 von 10');
        } else {
          await page.getByTestId('zum-start').click();
          await expect(page.getByTestId('starten')).toBeVisible();
        }
      });
    }
  });
}

const STUFEN = [
  ['leicht', 'Lehrling (leicht)', 'Neurozard · ohne neuronales Netz'],
  ['mittel', 'Taktiker (mittel)', 'Neurozard · Modell spezialist-v1'],
  ['schwer', 'Neurozard (schwer)', 'Neurozard · Modell spezialist-v1'],
];

// Eine Partie bis zur letzten Rundentafel; danach gilt der Spielstand nacheinander als Partie jeder Stufe.
for (const [breite, hoehe] of [[360, 800], [800, 360]]) {
  test.describe(`Stufen ${breite}×${hoehe}`, () => {
    test.use(telefon(breite, hoehe));
    test('Statuszeile nennt den Gegner ohne mehr Höhe; das Zertifikat nennt das Modell nur, wenn eines spielt', async ({ page }) => {
      await starte(page, { spieler: 6 });
      await page.getByTestId('ansage').waitFor();
      const status = page.locator('.status');
      const zeile = (await status.boundingBox()).height;
      expect(zeile).toBe(breite > hoehe ? 44 : 52);
      let tafeln = 0;
      await spieleBis(page, (art) => art === 'rundenende' && ++tafeln === 10);
      const stand = await page.evaluate(() => JSON.parse(localStorage.getItem('neurozard.spielstand')));
      for (const [stufe, gegner, modell] of STUFEN) {
        await page.evaluate((s) => localStorage.setItem('neurozard.spielstand', JSON.stringify(s)), { ...stand, stufe });
        await page.goto('/?pause=0');
        await page.getByTestId('fortsetzen').click();
        await page.getByTestId('naechste').click();
        const blatt = page.getByTestId('spielende');
        await expect(blatt.getByText(modell, { exact: true })).toBeInViewport({ ratio: 1 });
        await expect(blatt.getByText(/spezialist-v1/)).toHaveCount(stufe === 'leicht' ? 0 : 1);
        await expect(page.getByTestId('ergebnis')).toContainText(gegner);
        await expect(blatt.getByText('neurozard.github.io')).toBeInViewport({ ratio: 1 });
        // Neue Partie dieser Stufe: Gegner einmal in der Statuszeile, auch neben den längsten Angaben.
        await page.getByTestId('neu').click();
        await page.getByTestId('ansage').waitFor();
        await expect(page.getByText(`gegen ${gegner}`)).toHaveCount(1);
        await expect(status.getByTestId('gegner')).toHaveText(`gegen ${gegner}`);
        const eng = await status.evaluate((s) => {
          s.querySelector('[data-testid=runde]').textContent = 'Runde 20 von 20';
          s.querySelector('[data-testid=summe]').textContent = 'Angesagt 21 von 20';
          const trumpf = s.querySelector('.trumpf-feld .trumpf');
          trumpf.className = 'trumpf';
          trumpf.textContent = 'wird gewählt';
          const teile = [...s.children].map((k) => k.getBoundingClientRect());
          return {
            hoehe: s.getBoundingClientRect().height,
            // 1 px Spiel wie beim Tisch: quer ragen die 44-px-Knöpfe in die Trennlinie.
            passt: s.scrollWidth <= s.clientWidth && s.scrollHeight <= s.clientHeight + 1,
            ueberschneidet: teile.some((r, i) => i > 0 && r.left < teile[i - 1].right - 0.5),
          };
        });
        expect(eng, stufe).toEqual({ hoehe: zeile, passt: true, ueberschneidet: false });
        await pruefeSchrift(page);
      }
    });
  });
}

// Jede Kartenart als neue Karte in allen Größen, die die Hand vergibt.
test('die „neu“-Markierung überschneidet sich auf keiner Karte mit Zahl, Zeichen oder Name', async ({ page }) => {
  await starte(page);
  await page.getByTestId('ansage').waitFor();
  const befunde = await page.evaluate(() => {
    const arten = {
      zahl: ['farbe-gelb zahl', '<span class="ecke"><b>13</b><span>β</span></span><span class="fuss">Gelb</span>'],
      zauberer: ['weiss gross', '<b>W</b><span class="fuss">Zauberer</span>'],
      bombe: ['weiss sonder', '<span class="zeichen">∅</span><b class="titel">Bombe</b>'],
      wandler: ['weiss sonder', '<span class="zeichen">≈</span><b class="titel">Ge\u00adstalt\u00adwand\u00adler</b>'],
    };
    const befunde = [];
    const reihe = document.querySelector('.hand .reihe');
    for (const [breite, hoehe] of [[44, 44], [46, 50], [52, 56], [60, 66], [60, 80], [62, 92], [76, 112]]) {
      for (const [art, [klasse, inhalt]] of Object.entries(arten)) {
        const k = document.createElement('button');
        k.className = `karte ${klasse} neu flach${hoehe < 54 ? ' winzig' : ''}${hoehe >= 92 ? ' weit' : ''}`;
        k.dataset.karte = art === 'wandler' ? 'Gestaltwandler' : art;
        k.innerHTML = `${inhalt}<span class="neu-wort">neu</span>`;
        reihe.replaceChildren(k);
        k.style.setProperty('width', `${breite}px`);
        k.style.setProperty('height', `${hoehe}px`);
        const rand = k.getBoundingClientRect();
        const teile = [...k.querySelectorAll('.ecke b, .ecke > span, .fuss, .neu-wort, .zeichen, .titel, .gross > b, :scope > b')]
          .filter((t, i, alle) => t.checkVisibility() && alle.indexOf(t) === i)
          .map((t) => ({ name: t.textContent, r: t.getBoundingClientRect() }));
        for (const [i, a] of teile.entries()) {
          if (a.r.top < rand.top - 0.5 || a.r.bottom > rand.bottom + 0.5) befunde.push(`${art} ${breite}×${hoehe}: ${a.name} ragt heraus`);
          for (const b of teile.slice(i + 1)) {
            const x = Math.min(a.r.right, b.r.right) - Math.max(a.r.left, b.r.left);
            const y = Math.min(a.r.bottom, b.r.bottom) - Math.max(a.r.top, b.r.top);
            if (x > 1 && y > 1) befunde.push(`${art} ${breite}×${hoehe}: ${a.name} und ${b.name} um ${y.toFixed(1)} px`);
          }
        }
      }
    }
    return befunde;
  });
  expect(befunde).toEqual([]);
});

// --- Bedienung -------------------------------------------------------------------------------------------------------

test('alles beginnt mit etwas Abstand zum oberen Rand; der Anzeiger „am Zug“ ist rundum gerahmt', async ({ page }) => {
  const oben = (ort) => ort.evaluate((el) => el.getBoundingClientRect().top);
  await page.goto('/?seed=1&pause=0');
  expect(await oben(page.locator('#kopf button').first())).toBeGreaterThanOrEqual(18);
  await page.getByTestId('starten').click();
  await page.getByTestId('ansage').waitFor();
  expect(await oben(page.locator('.status'))).toBeGreaterThanOrEqual(14);
  const spalte = page.locator('.block .dran');
  const schatten = await spalte.evaluateAll((z) => z.map((el) => getComputedStyle(el).boxShadow.match(/inset/g).length));
  // Kopf und Ablage: drei Seiten, dazwischen links und rechts.
  expect(schatten).toEqual([3, 2, 2, 2, 2, 3]);
});

test('im Spiel nur „Regeln“ und „Menü“', async ({ page }) => {
  await starte(page);
  await expect(page.locator('button:not(.karte)').filter({ hasText: /Regeln|Menü|Info|Datenschutz|Beenden/ })).toHaveText(['Regeln', 'Menü']);
  await page.getByTestId('menue').click();
  await expect(page.getByTestId('menuefenster').getByRole('button')).toHaveText(['Beenden', 'Info', 'Datenschutz', 'Schließen']);
});

test('Hand: eine Reihe je Farbe, Trumpf zuerst, Sonderkarten zuletzt', async ({ page }) => {
  await starte(page, { spieler: 6 });
  let geprueft = 0;
  await spieleBis(page, async (art) => {
    if (art !== 'ansage') return false;
    const { reihen, trumpf } = await page.evaluate(() => ({
      trumpf: document.querySelector('.trumpf-feld .trumpf').textContent.split(' ').at(-1),
      reihen: [...document.querySelectorAll('.hand .reihe')].map((r) => [...r.children].map((k) => k.dataset.karte)),
    }));
    const gruppen = reihen.map((r) => [...new Set(r.map((k) => (/ \d+$/.test(k) ? k.split(' ')[0] : 'Sonder')))]);
    for (const g of gruppen) expect(g).toHaveLength(1);
    const namen = gruppen.flat();
    expect(new Set(namen).size).toBe(namen.length);
    if (namen.includes(trumpf)) expect(namen[0]).toBe(trumpf);
    if (namen.includes('Sonder')) expect(namen.at(-1)).toBe('Sonder');
    for (const r of reihen.filter((r) => / \d+$/.test(r[0]))) {
      const werte = r.map((k) => Number(k.split(' ')[1]));
      expect(werte).toEqual([...werte].sort((a, b) => a - b));
    }
    return ++geprueft === 8;
  });
});

test('Ansage per Direktwahl: alle Zahlen sichtbar, die gesperrte ist gesperrt', async ({ page }) => {
  await starte(page);
  await spieleBis(page, async (art) => art === 'ansage' && (await page.getByTestId('gesperrt').count()) > 0);
  const gesperrt = page.getByTestId('gesperrt');
  const runde = Number((await page.getByTestId('runde').textContent()).split(' ')[1]);
  const zahlen = page.locator('.zahlen button:not(.haupt)');
  await expect(zahlen).toHaveText([...Array(runde + 1).keys()].map(String));
  await expect(gesperrt).toBeDisabled();
  expect(await gesperrt.evaluate((z) => getComputedStyle(z).textDecorationLine)).toBe('line-through');
  const knopf = page.getByTestId('ansagen');
  await expect(knopf).toBeDisabled();
  await expect(knopf).toContainText(`${await gesperrt.textContent()} gesperrt`);
  await pruefeMasse(page);
  // Erst markieren, dann bestätigen; ein zweiter Tipp auf dieselbe Zahl sagt sie an.
  const erste = page.locator('.zahlen button:not(.haupt):enabled').first();
  const wert = await erste.textContent();
  await erste.click();
  await expect(erste).toHaveAttribute('aria-pressed', 'true');
  await expect(knopf).toHaveText(new RegExp(`^${wert} Stich`));
  await erste.click();
  await expect(page.getByTestId('ansage')).toHaveCount(0);
});

test('jede offene Karte erklärt sich; „Letzter Stich“ zeigt den vorigen Stich', async ({ page }) => {
  await starte(page, { spieler: 6 });
  const regel = page.getByTestId('kartenregel');
  const zu = () => page.getByTestId('zu').click();
  await page.getByTestId('ansage').waitFor();
  // Handkarte, während du nicht ausspielst, und die aufgedeckte Karte
  for (const ziel of [page.locator('.hand button.karte').first(), page.locator('button.stapel')]) {
    await ziel.click();
    await expect(regel.locator('.regelkarte p')).not.toBeEmpty();
    await expect(regel.getByTestId('regellink')).toContainText('Zur Regel: ');
    await pruefeMasse(page);
    await zu();
    await expect(regel).toHaveCount(0);
  }
  let gedimmt = false;
  let stich = false;
  let letzter = false;
  await spieleBis(page, async (art) => {
    if (art !== 'spielen') return false;
    await expect(page.getByTestId('meldung')).toContainText(/Du (eröffnest|bist am Zug)/);
    const grau = page.locator('.hand .karte.gedimmt');
    if (!gedimmt && (await grau.count())) {
      await grau.first().click();
      await expect(regel).toBeVisible();
      await zu();
      gedimmt = true;
    }
    const gelegt = page.locator('.block .ablage .karte');
    if (!stich && (await gelegt.count())) {
      await gelegt.first().click();
      await expect(regel.getByRole('heading')).toHaveText(await gelegt.first().getAttribute('data-karte'));
      await zu();
      stich = true;
    }
    if (!letzter && (await page.getByTestId('letzter').isEnabled())) {
      await page.getByTestId('letzter').click();
      const fenster = page.getByTestId('letzter-stich');
      await expect(fenster.locator('figure')).toHaveCount(6);
      await expect(fenster).toContainText(/Stich gewonnen|zählte für niemanden/);
      await pruefeMasse(page);
      await zu();
      letzter = true;
    }
    return gedimmt && stich && letzter;
  });
});

test.describe('quer', () => {
  test.use(telefon(800, 360));
  test('der Start steht zweispaltig auf einem Bildschirm', async ({ page }) => {
    await page.goto('/');
    await page.getByText('Alle Stufen sind bereit.').waitFor();
    for (const stufe of ['leicht', 'mittel', 'schwer']) {
      await page.locator(`input[name=stufe][value="${stufe}"]`).check({ force: true });
      await expect(page.getByTestId('starten')).toBeInViewport({ ratio: 1 });
      expect(await page.evaluate(() => document.scrollingElement.scrollHeight - innerHeight)).toBeLessThanOrEqual(0);
    }
    const [titel, wahl] = await Promise.all([page.getByRole('heading', { level: 1 }).boundingBox(), page.locator('.formular').boundingBox()]);
    expect(wahl.x).toBeGreaterThan(titel.x + titel.width / 2);
    await pruefeMasse(page);
  });
});

for (const bewegung of ['no-preference', 'reduce']) {
  test(`Bewegung beim Legen und beim Stichgewinn: ${bewegung}`, async ({ page }) => {
    await page.emulateMedia({ reducedMotion: bewegung });
    await page.addInitScript(() => {
      window.bewegungen = new Set();
      addEventListener('animationstart', (e) => window.bewegungen.add(e.animationName), true);
    });
    await starte(page, { adresse: '/?seed=1&pause=400' });
    await spieleBis(page, async (art) => art === 'spielen' && (await page.getByTestId('letzter').isEnabled()));
    expect((await page.evaluate(() => [...window.bewegungen])).sort()).toEqual(bewegung === 'reduce' ? [] : ['gewinnen', 'legen']);
  });
}
