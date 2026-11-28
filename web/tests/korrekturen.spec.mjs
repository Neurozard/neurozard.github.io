// Fehler und Verbesserungen aus der Prüfung der Oberfläche (W4c); die Nummern sind die der Mängelliste.
import { expect, klickeDurch, pruefeMasse, starte, test } from './hilfen.mjs';

const SCHLUESSEL = 'neurozard.spielstand';
const FARBNAMEN = { rot: 'Rot', gelb: 'Gelb', blau: 'Blau', gruen: 'Grün' };

const gespeichert = (page) => page.evaluate((k) => JSON.parse(localStorage.getItem(k)), SCHLUESSEL);
const zustand = (page) => page.evaluate(() => window.mitschnitt.zustand);
const ereignisse = (page) => page.evaluate(() => window.mitschnitt.ereignisse);
// Je Sitz aus dem Anschreibeblock: Kopf, Ansage, Stiche, Punkte.
const spielerZeilen = (page) => page.evaluate(() => [...document.querySelectorAll('.block [data-feld=kopf]')].map((kopf) =>
  [kopf.textContent, ...['ansage', 'stiche', 'punkte'].map((f) =>
    document.querySelector(`.block [data-sitz="${kopf.dataset.sitz}"][data-feld=${f}]`).textContent)]));
const spaltenKoepfe = (page) => page.locator('.block [data-feld=kopf]').evaluateAll((k) => k.map((s) =>
  `${s.querySelector('.platz').textContent} ${s.querySelector('.name').textContent}`));

// Merkt sich die letzte Antwort auf `state` und alle Ereignisse, so wie die Engine sie an die Oberfläche schickt.
async function schneideMit(page) {
  await page.addInitScript(() => {
    window.mitschnitt = { zustand: null, ereignisse: [] };
    const Echt = Worker;
    window.Worker = class extends Echt {
      constructor(...a) {
        super(...a);
        this.addEventListener('message', ({ data }) => {
          const r = data.antwort;
          if (!r?.ok) return;
          if ('hand' in r) window.mitschnitt.zustand = r;
          if (r.ereignisse && !('anzahl' in r)) window.mitschnitt.ereignisse.push(...r.ereignisse);
        });
      }
    };
  });
}

// Klickt weiter bis zur ersten Entscheidung oder Tafel, an der `bedingung` zutrifft, und lässt sie stehen.
async function spieleBis(page, bedingung) {
  const halt = new Error('halt');
  await expect(klickeDurch(page, {
    beiSchritt: async (art) => {
      if (await bedingung(art)) throw halt;
    },
  })).rejects.toBe(halt);
}

// Gesamtpunkte absteigend, bei Gleichstand Sitzfolge; gleiche Punkte teilen sich den Platz.
const platz = (punkte, p) => 1 + punkte.filter((x) => x > punkte[p]).length;
const rangfolge = (punkte) => [...punkte.keys()].sort((a, b) => punkte[b] - punkte[a] || a - b);
const name = (p) => (p === 0 ? 'Du' : `Bot ${p}`);

test('Nr. 2: offene Ansagen stehen als „–“ da, eine angesagte 0 als „0“', async ({ page }) => {
  await schneideMit(page);
  await starte(page, { spieler: 6 });
  let nullen = 0;
  let offen = 0;
  await spieleBis(page, async (art) => {
    if (art !== 'ansage') return false;
    const z = await zustand(page);
    const angesagt = new Map((await ereignisse(page)).reduce((liste, e) => {
      if (e.typ === 'rundenstart') liste.length = 0;
      if (e.typ === 'ansage') liste.push([e.spieler, e.wert]);
      return liste;
    }, []));
    const zeilen = await spielerZeilen(page);
    for (let p = 0; p < 6; p++) {
      expect(z.ansagen[p], `Sitz ${p}`).toBe(angesagt.has(p) ? angesagt.get(p) : null);
      expect(zeilen[p][1], `Sitz ${p}`).toBe(angesagt.has(p) ? String(angesagt.get(p)) : '–');
      if (!angesagt.has(p)) offen++;
      else if (angesagt.get(p) === 0) nullen++;
    }
    return offen > 0 && nullen > 0;
  });
});

test('Nr. 3: Werwolf eines Bots – alte Trumpfkarte durchgestrichen, Meldung bis zum ersten Stich', async ({ page }) => {
  await schneideMit(page);
  await starte(page, { spieler: 6 });
  await spieleBis(page, async (art) => {
    const z = await zustand(page);
    return art === 'ansage' && z.werwolf !== null && z.werwolf !== 0 && z.runde >= 2;
  });
  const { runde, werwolf, trumpf, trumpfkarte } = await zustand(page);
  const trumpfwort = trumpf === 'kein' ? 'kein Trumpf' : FARBNAMEN[trumpf];
  const meldung = page.getByTestId('werwolf');
  const alteKarte = page.locator('.stapel .karte.genommen');
  await expect(meldung).toHaveText(new RegExp(
    `^Bot ${werwolf} hat mit dem Werwolf (\\S+ )?${trumpfkarte.name}n? genommen\\. Trumpf jetzt: ${trumpfwort}\\.$`));
  await expect(alteKarte).toHaveAttribute('aria-label', trumpfkarte.name);
  expect(await alteKarte.evaluate((k) => getComputedStyle(k, '::after').backgroundImage)).toContain('gradient');
  await expect(page.locator('button.stapel')).toHaveAccessibleName(`Aufgedeckt: ${trumpfkarte.name}, vom Werwolf genommen`);
  await pruefeMasse(page);

  let vorStich = 0;
  let nachStich = 0;
  await spieleBis(page, async (art) => {
    if (art === 'rundenende') return true;
    if (art !== 'spielen') return false;
    const z = await zustand(page);
    await expect(alteKarte).toHaveCount(1);
    if (z.letzterStich === null) {
      vorStich++;
      await expect(meldung).toBeVisible();
    } else {
      nachStich++;
      await expect(meldung).toHaveCount(0);
    }
    return false;
  });
  expect(vorStich, `Runde ${runde}`).toBeGreaterThan(0);
  expect(nachStich, `Runde ${runde}`).toBeGreaterThan(0);
});

test('Nr. 3: eigener Werwolf – Erklärung und markierte neue Karte', async ({ page }) => {
  await schneideMit(page);
  await starte(page, { spieler: 3 });
  await spieleBis(page, async (art) => art === 'dialog'
    && (await page.locator('[data-testid=dialog] h2').textContent()).startsWith('Werwolf'));
  const { trumpfkarte } = await zustand(page);
  const meldung = page.getByTestId('werwolf');
  await expect(meldung).toContainText('Du hattest den Werwolf');
  await expect(meldung).toContainText(trumpfkarte.name);
  const neu = page.locator('.hand .karte.neu');
  await expect(neu).toHaveCount(1);
  await expect(neu).toHaveAttribute('data-karte', trumpfkarte.name);
  await expect(neu).toHaveAccessibleName(`${trumpfkarte.name}, neu durch den Werwolf`);
  await expect(neu.locator('.neu-wort')).toHaveText('neu');
  await pruefeMasse(page);
  await page.getByTestId('option').first().click();
  await page.getByTestId('ansage').waitFor();
  await expect(meldung).toHaveText(new RegExp(`^Du hast mit dem Werwolf .*${trumpfkarte.name}n? genommen\\. Trumpf jetzt: .+\\.$`));
  await expect(neu).toHaveCount(1);
});

test('Nr. 4: Rundentafel nach Punkten mit Platz, Block in Sitzfolge mit Platz', async ({ page }) => {
  await schneideMit(page);
  await starte(page, { spieler: 6 });
  let tafeln = 0;
  let umsortiert = 0;
  let gleich = 0;
  await spieleBis(page, async (art) => {
    if (art === 'rundenende') {
      const e = (await ereignisse(page)).filter((x) => x.typ === 'rundenende').at(-1);
      const reihe = rangfolge(e.gesamt);
      const namen = await page.locator('[data-testid=rundenende] tbody th').allTextContents();
      expect(namen).toEqual(reihe.map((p) => `${platz(e.gesamt, p)}. ${name(p)}`));
      await pruefeMasse(page);
      if (reihe.some((p, i) => p !== i)) umsortiert++;
      if (new Set(e.gesamt).size < 6) gleich++;
      return ++tafeln === 4;
    }
    if (art === 'ansage' && tafeln > 0) {
      const { punkte } = await zustand(page);
      expect(await spaltenKoepfe(page)).toEqual(punkte.map((_, p) => `${platz(punkte, p)}. ${name(p)}`));
      await pruefeMasse(page);
    }
    return false;
  });
  expect(umsortiert).toBeGreaterThan(0);
  expect(gleich).toBeGreaterThan(0);
});

// Hält nach jedem Neuzeichnen den Tisch fest.
async function beobachteTisch(page) {
  await page.addInitScript(() => {
    window.stichenden = [];
    new MutationObserver(() => {
      const meldung = document.querySelector('[data-testid=meldung]')?.textContent ?? '';
      if (!/^Stich an |gewinn(s?t) den Stich|^Bombe: Der Stich/.test(meldung)) return;
      const schluessel = `${document.querySelector('[data-testid=runde]').textContent} ${window.mitschnitt.ereignisse.filter((e) => e.typ === 'stich').length}`;
      if (window.stichenden.at(-1)?.schluessel === schluessel) return;
      const sieger = document.querySelector('.block td.gewinnt');
      window.stichenden.push({
        schluessel,
        meldung,
        karten: document.querySelectorAll('.block .ablage .karte').length,
        stiche: [...document.querySelectorAll('.block td[data-feld=stiche]')].map((z) => Number(z.textContent)),
        dran: document.querySelectorAll('.block .dran, .block [aria-current]').length,
        handeln: document.querySelector('.handeln').textContent,
        sieger: sieger && {
          text: sieger.querySelector('.wort').textContent,
          sitz: Number(sieger.dataset.sitz),
          rahmen: getComputedStyle(sieger).boxShadow,
          feld: getComputedStyle(sieger).backgroundColor,
        },
      });
    }).observe(document, { subtree: true, childList: true, characterData: true });
  });
}

for (const spieler of [3, 6]) {
  test(`Nr. 5: Stichende ohne Widerspruch, jeder Stich gezählt (${spieler} Spieler)`, async ({ page }) => {
    await schneideMit(page);
    await beobachteTisch(page);
    await starte(page, { spieler });
    await klickeDurch(page);
    const enden = await page.evaluate(() => window.stichenden);
    // Soll aus den Ereignissen der Engine; die Rundenabrechnung bestätigt es.
    const soll = [];
    let stiche = Array(spieler).fill(0);   // die erste Runde meldet keine Antwort mit Ereignissen
    let bomben = 0;
    for (const e of await ereignisse(page)) {
      if (e.typ === 'rundenstart') stiche = Array(spieler).fill(0);
      if (e.typ === 'stich') {
        if (e.bombe) bomben++;
        else stiche[e.gewinner]++;
        soll.push({ gewinner: e.gewinner, bombe: e.bombe, stiche: [...stiche] });
      }
      if (e.typ === 'rundenende') expect(stiche).toEqual(e.stiche);
    }
    expect(enden.length).toBe(soll.length);
    expect(bomben).toBeGreaterThan(0);
    const gold = 'rgb(194, 155, 75)';
    for (const [i, ist] of enden.entries()) {
      const s = soll[i];
      expect(ist.karten, ist.schluessel).toBe(spieler);
      expect(ist.stiche, ist.schluessel).toEqual(s.stiche);
      expect(ist.dran, ist.schluessel).toBe(0);
      expect(ist.handeln, ist.schluessel).not.toContain('am Zug');
      if (s.bombe) {
        expect(ist.sieger, ist.schluessel).toBeNull();
        expect(ist.meldung).toMatch(/^Bombe: Der Stich zählt für niemanden\./);
      } else {
        const wer = s.gewinner === 0 ? 'Du gewinnst' : `Bot ${s.gewinner} gewinnt`;
        expect(ist.meldung).toBe(`${wer} den Stich.`);
        // Der Gewinner bekommt unter seiner Spalte Rahmen, Goldfläche und Wort.
        expect(ist.sieger.sitz).toBe(s.gewinner);
        expect(ist.sieger.text).toBe('gewinnt');
        expect(ist.sieger.rahmen).toContain('inset');
        expect(ist.sieger.feld).toBe(gold);
      }
    }
  });
}

for (const [fall, bis] of [['mitten in der Partie', 2], ['nach der letzten Runde', 10]]) {
  test(`Nr. 11: unbestätigte Rundentafel kommt nach dem Neuladen wieder (${fall})`, async ({ page }) => {
    await starte(page, { spieler: 6 });
    let tafeln = 0;
    await spieleBis(page, (art) => art === 'rundenende' && ++tafeln === bis);
    const tafel = page.getByTestId('rundenende');
    const text = await tafel.textContent();
    // zweimal: Auch die wiederhergestellte Tafel ist noch nicht bestätigt.
    for (let i = 0; i < 2; i++) {
      await page.goto('/?pause=0');
      await page.getByTestId('fortsetzen').click();
      await expect(tafel).toBeVisible();
      expect(await tafel.textContent()).toBe(text);
    }
    await pruefeMasse(page);
    await page.getByTestId('naechste').click();
    if (bis === 10) {
      await expect(page.getByTestId('spielende')).toBeVisible();
      expect(await gespeichert(page)).toBeNull();
      return;
    }
    await expect(page.getByTestId('runde')).toHaveText(`Runde ${bis + 1} von 10`);
    // Bestätigt: Nach dem nächsten Neuladen geht es ohne Tafel weiter.
    await page.goto('/?pause=0');
    await page.getByTestId('fortsetzen').click();
    await expect(page.getByTestId('runde')).toHaveText(`Runde ${bis + 1} von 10`);
    await expect(tafel).toHaveCount(0);
    expect((await klickeDurch(page)).runden).toBe(10 - bis);
  });
}

// Kontrast jedes Textes auf einer Karte, mit den Filtern der Karte (brightness, saturate) auf sRGB gerechnet wie im Browser.
const kontraste = (karten) => karten.evaluateAll((liste) => liste.flatMap((karte) => {
  const filter = getComputedStyle(karte).filter;
  const stufen = [...filter.matchAll(/([a-z-]+)\(([\d.]+)\)/g)].map(([, art, wert]) => [art, Number(wert)]);
  if (filter !== 'none' && stufen.some(([art]) => art !== 'brightness' && art !== 'saturate')) throw new Error(filter);
  if (Number(getComputedStyle(karte).opacity) !== 1) throw new Error('opacity');
  const farbe = (css) => css.match(/[\d.]+/g).map(Number);
  const gefiltert = (rgb) => stufen.reduce(([r, g, b], [art, s]) => {
    const neu = art === 'brightness' ? [r * s, g * s, b * s] : [
      (0.213 + 0.787 * s) * r + (0.715 - 0.715 * s) * g + (0.072 - 0.072 * s) * b,
      (0.213 - 0.213 * s) * r + (0.715 + 0.285 * s) * g + (0.072 - 0.072 * s) * b,
      (0.213 - 0.213 * s) * r + (0.715 - 0.715 * s) * g + (0.072 + 0.928 * s) * b,
    ];
    return neu.map((x) => Math.min(255, Math.max(0, x)));
  }, rgb.slice(0, 3));
  const helligkeit = (rgb) => rgb.map((x) => x / 255)
    .map((x) => (x <= 0.04045 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4))
    .reduce((summe, x, i) => summe + x * [0.2126, 0.7152, 0.0722][i], 0);
  return [karte, ...karte.querySelectorAll('*')]
    .filter((el) => [...el.childNodes].some((k) => k.nodeType === 3 && k.textContent.trim()))
    .map((el) => {
      let grund = el;
      while (farbe(getComputedStyle(grund).backgroundColor)[3] === 0) grund = grund.parentElement;
      const [a, b] = [getComputedStyle(el).color, getComputedStyle(grund).backgroundColor]
        .map((c) => helligkeit(gefiltert(farbe(c)))).sort((x, y) => y - x);
      return { karte: karte.dataset.karte, text: el.textContent, wert: (a + 0.05) / (b + 0.05) };
    });
}));

test('Nr. 8: gesperrte Karten mit Grund, schwächer gedimmt und lesbar', async ({ page }) => {
  await schneideMit(page);
  await starte(page, { spieler: 3 });
  const farben = new Set();
  let ohne = 0;
  await spieleBis(page, async (art) => {
    if (art !== 'spielen') return false;
    const gedimmt = page.locator('.hand .karte.gedimmt');
    const grund = page.getByTestId('grund');
    if (!(await gedimmt.count())) {
      ohne++;
      await expect(grund).toHaveCount(0);
      return false;
    }
    const { stich } = await zustand(page);
    await expect(grund).toHaveText(`Du musst ${FARBNAMEN[stich.farbe]} bedienen.`);
    // Der Grund bleibt, wenn eine Karte markiert ist. (Die erste lässt `klickeDurch` danach markieren und spielen.)
    if ((await page.locator('.hand button.karte:not(.gedimmt)').count()) > 1) {
      await page.locator('.hand button.karte:not(.gedimmt)').last().click();
      await expect(grund).toBeVisible();
      await expect(page.getByTestId('spielen')).toBeEnabled();
    }
    for (const k of await kontraste(gedimmt)) {
      expect(k.wert, `${k.karte}: „${k.text}“`).toBeGreaterThanOrEqual(4.5);
      farben.add(k.karte.split(' ')[0]);
    }
    // weiterhin deutlich abgesetzt
    expect(await gedimmt.first().evaluate((k) => getComputedStyle(k).transform)).not.toBe('none');
    return Object.values(FARBNAMEN).every((f) => farben.has(f));
  });
  expect(ohne).toBeGreaterThan(0);
  await pruefeMasse(page);
});

test('Nr. 16: „Neue Partie“ fragt nach, bevor der Spielstand gelöscht wird', async ({ page }) => {
  await starte(page);
  await klickeDurch(page, { runden: 1 });
  await page.goto('/?seed=1&pause=0');
  // Ein Browserdialog käme hier nicht mehr vor.
  page.on('dialog', () => { throw new Error('Browserdialog'); });
  await page.getByTestId('neue-partie').click();
  const frage = page.getByTestId('rueckfrage');
  await expect(frage).toContainText('Die angefangene Partie (Runde 2 von 15) wird verworfen.');
  await pruefeMasse(page);
  await page.getByTestId('nein').click();
  await expect(frage).toHaveCount(0);
  await expect(page.getByTestId('gespeichert')).toBeVisible();
  // Auch die Escape-Taste behält die Partie.
  await page.getByTestId('neue-partie').click();
  await page.keyboard.press('Escape');
  await expect(frage).toHaveCount(0);
  expect(await gespeichert(page)).not.toBeNull();
  await page.getByTestId('neue-partie').click();
  await page.getByTestId('ja').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  expect(await gespeichert(page)).toBeNull();
});
