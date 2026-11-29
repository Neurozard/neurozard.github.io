import { readFileSync } from 'node:fs';
import { expect, klickeDurch, pruefeMasse, pruefeSchrift, pruefeWortmarke, starte, test } from './hilfen.mjs';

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
  await page.getByTestId('zum-start').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  expect(protokoll.anfragen.some((u) => /\/wasm\/simd\/engine-[0-9a-f]{10}\.wasm$/.test(u))).toBe(true);
});

test('eine Runde gegen „schwer“', async ({ page, protokoll }) => {
  await starte(page, { stufe: 'schwer' });
  const bilanz = await klickeDurch(page, { runden: 3 });
  expect(bilanz.runden).toBe(3);
  // belegt zugleich, dass der Mitschnitt die Anfragen des Workers sieht
  expect(protokoll.anfragen.some((u) => /\/models\/wert006-[0-9a-f]{10}\.wznn$/.test(u))).toBe(true);
});

test('ohne SIMD', async ({ page, protokoll }) => {
  await starte(page, { adresse: '/?seed=3&pause=0&simd=0', stufe: 'mittel' });
  expect((await klickeDurch(page, { runden: 4 })).runden).toBe(4);
  expect(protokoll.anfragen.some((u) => /\/wasm\/engine-[0-9a-f]{10}\.wasm$/.test(u))).toBe(true);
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
    // Im Spiel stehen Info und Datenschutz im Menü.
    if (seite !== 'regeln') await page.getByTestId('menue').click();
    await page.getByTestId(`seite-${seite}`).click();
    await expect(page.getByTestId('seite')).toBeVisible();
    await pruefeMasse(page);
    await page.getByTestId('schliessen').click();
  }
  await expect(meldung).toHaveText(stand);
  await page.getByTestId('menue').click();
  await page.getByTestId('beenden').click();
  await page.getByTestId('ja').click();
  await expect(page.getByTestId('starten')).toBeVisible();
  // Eine neue Partie läuft sauber an, obwohl die alte mitten im Warten beendet wurde.
  await page.getByTestId('starten').click();
  await expect(page.getByTestId('runde')).toHaveText('Runde 1 von 15');
});

test('zu sechst passt jeder Text auf seine Karte', async ({ page }) => {
  await starte(page, { spieler: 6 });
  await klickeDurch(page, { beiSchritt: () => pruefeSchrift(page) });
});

test('die Kurzregel steht nur in der Beschreibung der gewählten Karte', async ({ page }) => {
  const sonderkarten = ['Drache', 'Fee', 'Bombe', 'Werwolf', 'Jongleur', 'Wolke', 'Gestaltwandler'];
  const gefunden = new Error('gefunden');
  await starte(page);
  await expect(klickeDurch(page, {
    beiSchritt: async (art) => {
      if (art !== 'spielen') return;
      for (const name of sonderkarten) {
        const knopf = page.locator(`.hand button.karte[data-karte="${name}"]:not(.gedimmt)`);
        if (!(await knopf.count())) continue;
        await expect(knopf.locator('.titel')).toHaveText(new RegExp(name.split('').join('\u00ad?')));
        const aufKarte = (await knopf.textContent()).replaceAll('\u00ad', '');
        expect(aufKarte).toMatch(new RegExp(`^.${name}$`));
        await knopf.click();
        const beschreibung = page.getByTestId('beschreibung');
        await expect(beschreibung.locator('strong')).toHaveText(name);
        await expect(beschreibung.locator('span')).not.toBeEmpty();
        await pruefeSchrift(page);
        throw gefunden;
      }
    },
  })).rejects.toBe(gefunden);
});

for (const [tempo, dauer] of [['langsam', 1500], ['normal', 850], ['schnell', 350]]) {
  test(`die Bedenkzeit hängt am Tempo: ${tempo}`, async ({ page }) => {
    await page.addInitScript(() => {
      window.zuege = [];
      const Echt = Worker;
      window.Worker = class extends Echt {
        offen = new Map();
        constructor(...a) {
          super(...a);
          this.addEventListener('message', ({ data }) => {
            if (!this.offen.has(data.id) || !data.antwort) return;
            window.zuege.push({ zeitMs: this.offen.get(data.id), dauerMs: data.antwort.dauerMs });
            this.offen.delete(data.id);
          });
        }
        postMessage(m) {
          if (m.typ === 'botStep') this.offen.set(m.id, m.zeitMs);
          super.postMessage(m);
        }
      };
    });
    await page.goto('/?seed=1');
    await page.locator('input[name=stufe][value="schwer"]').check({ force: true });
    await page.locator(`input[name=tempo][value="${tempo}"]`).check({ force: true });
    await page.getByTestId('starten').click();
    await klickeDurch(page, { runden: 2 });
    const zuege = await page.evaluate(() => window.zuege);
    // Nach einem gewöhnlichen Ereignis bleibt fast die ganze Anzeigedauer des Tempos.
    expect(zuege.filter((z) => z.zeitMs > dauer * 0.85 && z.zeitMs <= dauer).length).toBeGreaterThan(0);
    // Kein Bot-Zug rechnet länger als die Bedenkzeit, begrenzt auf 500 bis 1500 ms. Dass die Engine sie auch ausschöpft,
    // prüft tests/test_api.c (P-10): In den ersten Runden endet die Suche vorher.
    expect(zuege.filter((z) => z.dauerMs > 100).length).toBeGreaterThan(2);
    for (const { zeitMs, dauerMs } of zuege) {
      expect(dauerMs, `zeitMs ${zeitMs}`).toBeLessThan(Math.min(1500, Math.max(500, zeitMs)) + 400);
    }
  });
}

test('Regeln, Info und Datenschutz', async ({ page }) => {
  await page.goto('/');
  await pruefeMasse(page);
  await page.getByTestId('seite-info').click();
  await expect(page.getByTestId('hinweistext')).toHaveText(hinweis);
  const lizenz = page.getByRole('link', { name: 'Apache-2.0' });
  await expect(lizenz).toHaveAttribute('href', '/LICENSE.txt');
  expect(await (await page.request.get('/LICENSE.txt')).text()).toContain('Apache License');
  await expect(page.getByRole('link', { name: 'Lizenzen der Fremdbestandteile' }))
    .toHaveAttribute('href', '/THIRD-PARTY-NOTICES.txt');
  expect(await (await page.request.get('/THIRD-PARTY-NOTICES.txt')).text()).toContain('musl libc');
  await expect(page.getByTestId('seite')).not.toContainText('folgt');
  await expect(page.getByRole('link', { name: 'Quellcode auf GitHub' }))
    .toHaveAttribute('href', 'https://github.com/neurozard/neurozard.github.io');
  await page.getByTestId('schliessen').click();
  await page.getByTestId('seite-regeln').click();
  await expect(page.getByTestId('seite')).toContainText('Hausregel');
  await page.getByTestId('schliessen').click();
  await expect(page.getByTestId('seite')).toHaveCount(0);
});

// Der Name des Spiels steht nur im Hinweistext (Info) und im Abschnitt „Quellen“ (Regeln), sonst nirgends: weder auf dem Start
// noch auf Datenschutz noch am Tisch oder auf der Rundentafel.
test('„Wizard“ nur im markierten Hinweis und in den Quellen', async ({ page }) => {
  await page.goto('/');
  await pruefeWortmarke(page);
  for (const [seite, erwartet] of [['info', ['hinweis']], ['regeln', ['quelle']], ['datenschutz', []]]) {
    await page.getByTestId(`seite-${seite}`).click();
    await expect(page.getByTestId('seite')).toBeVisible();
    await pruefeWortmarke(page, erwartet);
    await page.getByTestId('schliessen').click();
  }
  await starte(page, { adresse: '/?seed=1&pause=0' });
  await klickeDurch(page, { runden: 1, beiSchritt: () => pruefeWortmarke(page) });
});

// Die Überschrift steht im Dialog sichtbar unter dem festen Kopf.
async function pruefeImBlick(page, titel) {
  const dialog = page.getByTestId('seite');
  const ueberschrift = dialog.getByRole('heading', { level: 3, name: titel, exact: true });
  await expect(ueberschrift).toBeVisible();
  await expect.poll(async () => {
    const kopf = await dialog.locator('.seitenkopf').boundingBox();
    const rahmen = await dialog.boundingBox();
    const u = await ueberschrift.boundingBox();
    return u.y >= kopf.y + kopf.height - 1 && u.y + u.height <= rahmen.y + rahmen.height;
  }).toBe(true);
}

test('Regeln: Inhaltsverzeichnis und Sprung zu jedem Abschnitt', async ({ page }) => {
  await page.goto('/');
  await page.getByTestId('seite-regeln').click();
  const inhalt = page.getByTestId('regel-inhalt');
  await expect(inhalt).toBeVisible();
  const titel = await inhalt.getByRole('link').allTextContents();
  expect(titel).toEqual(['Ziel', 'Karten', 'Runden', 'Trumpf', 'Ansage', 'Hausregel', 'Ausspielen', 'Wer den Stich gewinnt', 'Punkte',
    'Sonderkarten', 'Drache', 'Fee', 'Bombe', 'Werwolf', 'Jongleur', 'Wolke', 'Gestaltwandler', 'Quellen']);
  for (const t of ['Gestaltwandler', 'Hausregel', 'Drache', 'Quellen']) {
    await page.getByTestId('seite').locator('.seitenkopf').evaluate((k) => k.parentElement.scrollTo(0, 0));
    await inhalt.getByRole('link', { name: t, exact: true }).click();
    await pruefeImBlick(page, t);
  }
  // Die Adresse bleibt ohne Marke: Ein Neuladen zeigt wieder den Start.
  await expect(page).toHaveURL('/');
  for (const link of await inhalt.getByRole('link').all()) {
    const { width, height } = await link.boundingBox();
    expect(Math.min(width, height)).toBeGreaterThanOrEqual(43.5);
  }
});

// Quellen: drei Verweise auf AMIGO, jeder im neuen Tab und ohne Verweiser; abgerufen wird beim Öffnen nichts (die Prüfung auf
// fremde Ursprünge in hilfen.mjs gilt für jeden Test).
test('Regeln: Abschnitt Quellen mit drei Verweisen auf AMIGO', async ({ page }) => {
  await page.goto('/');
  await page.getByTestId('seite-regeln').click();
  const seite = page.getByTestId('seite');
  await expect(seite.locator('#regel-quellen + p')).toHaveText('Wizard ist ein Kartenspiel von Ken Fisher, im deutschsprachigen Raum '
    + 'erschienen bei der AMIGO Spiel + Freizeit GmbH. Die Sonderkarten folgen den Jubiläumsausgaben von AMIGO.');
  const links = await seite.getByTestId('quellen').locator('a').evaluateAll((as) => as.map((a) => [a.textContent, a.href, a.target, a.rel]));
  expect(links).toEqual([
    ['Sonderkarten erklärt (AMIGO-Blog)', 'https://blog.amigo-spiele.de/2021/06/30/sonderkarten-wizard-jubilaeumsedition/', '_blank', 'noopener noreferrer'],
    ['Wizard 30-Jahre-Edition (AMIGO)', 'https://www.amigo-spiele.de/kartenspiele/wizard-30-jahre-edition_2601_1258', '_blank', 'noopener noreferrer'],
    ['Regel-FAQ (AMIGO-Blog)', 'https://blog.amigo-spiele.de/2026/03/19/wizard-regel-faq/', '_blank', 'noopener noreferrer'],
  ]);
});

const SONDER = ['Drache', 'Fee', 'Bombe', 'Werwolf', 'Jongleur', 'Wolke', 'Gestaltwandler'];
const abschnittZu = (name) => SONDER.find((s) => name.startsWith(s)) ?? 'Wer den Stich gewinnt';

test('aus Kartenfenster und Kurzregel direkt zum Abschnitt der Regeln', async ({ page }) => {
  await starte(page, { adresse: '/?seed=1&pause=0', stufe: 'leicht' });
  // Kartenfenster: die aufgedeckte Karte antippen.
  const aufgedeckt = page.locator('[data-fokus=aufgedeckt]');
  await expect(aufgedeckt).toBeVisible();
  const trumpfkarte = (await aufgedeckt.getAttribute('aria-label')).replace(/^Aufgedeckt: /, '').replace(/,.*$/, '');
  await aufgedeckt.click();
  const fenster = page.getByTestId('kartenregel');
  await expect(fenster.getByTestId('regellink')).toHaveText(`Zur Regel: ${abschnittZu(trumpfkarte)}`);
  await fenster.getByTestId('regellink').click();
  await expect(fenster).toHaveCount(0);
  await pruefeImBlick(page, abschnittZu(trumpfkarte));
  await page.getByTestId('schliessen').click();
  // Kurzregel: im Kartenspiel eine spielbare Karte der Hand markieren.
  for (;;) {
    const art = await page.locator('[data-testid="spielen"], [data-testid="ansage"], [data-testid="dialog"]').first()
      .getAttribute('data-testid');
    if (art === 'spielen') break;
    if (art === 'ansage') {
      await page.locator('.zahlen button:not(.haupt):enabled').first().click();
      await page.getByTestId('ansagen').click();
    } else {
      await page.getByTestId('option').first().click();
      if (await page.getByTestId('bestaetigen').count()) await page.getByTestId('bestaetigen').click();
    }
  }
  const karte = page.locator('.hand button.karte:not(.gedimmt)').first();
  const name = await karte.getAttribute('aria-label');
  await karte.click();
  const link = page.getByTestId('beschreibung').getByTestId('regellink');
  await expect(link).toHaveText('Regel ›');
  await link.click();
  await pruefeImBlick(page, abschnittZu(name));
  await page.getByTestId('schliessen').click();
  await expect(page.getByTestId('seite')).toHaveCount(0);
  // Die Markierung bleibt; gespielt wird erst mit „spielen“.
  await expect(page.getByTestId('spielen')).toBeVisible();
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
  const geladen = page.waitForResponse('**/models/wert006-*.wznn');
  freigeben();
  await (await geladen).finished();
  // Die laufende Partie übersteht das Eintreffen der Modelle.
  expect((await klickeDurch(page, { runden: 3 })).runden).toBe(3);
});

for (const [fall, muster, antwort] of [
  ['Ladefehler', '**/models/gen007-*.wznn', { status: 404, body: '' }],
  ['falsche Prüfsumme', '**/models/gen007-*.wznn', { status: 200, body: 'beschädigt' }],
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
