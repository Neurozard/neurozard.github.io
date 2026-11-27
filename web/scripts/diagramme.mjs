// Erzeugt beim Build aus analyse/daten/ die Diagramme der Auswertungsseite: statisches SVG, dazu Zusammenfassung und Tabelle.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';

const SPIELER = ['3', '4', '5', '6'];
const KOMBINATIONEN = ['neu/neu', 'neu/alt', 'alt/neu'];

function lies(ordner, name) {
  const [kopf, ...zeilen] = readFileSync(join(ordner, name), 'utf-8').trim().split('\n').map((z) => z.split(','));
  return zeilen.map((z) => Object.fromEntries(kopf.map((spalte, i) => [spalte, z[i]])));
}

const zahl = (wert, stellen) => Number(wert).toFixed(stellen).replace(/^-(?=[0.]*$)/, '').replace('.', ',').replace('-', '−');
const plus = (wert, stellen) => (Number(zahl(wert, stellen).replace(',', '.').replace('−', '-')) > 0 ? '+' : '') + zahl(wert, stellen);
const prozent = (anteil, stellen = 1) => `${zahl(100 * anteil, stellen)} %`;
const von = (werte) => [Math.min(...werte), Math.max(...werte)];
const aufzaehlung = (teile) => teile.length < 2 ? teile.join('') : `${teile.slice(0, -1).join(', ')} und ${teile.at(-1)}`;
const r = (x) => Math.round(x * 10) / 10;

// Formen und Strichmuster unterscheiden die Reihen auch ohne Farbe; die Farben stehen in auswertung.css.
function marke(form, x, y, hohl) {
  const klasse = hohl ? 'marke hohl' : 'marke';
  if (form === 'kreis') return `<circle class="${klasse}" cx="${r(x)}" cy="${r(y)}" r="4.5"/>`;
  if (form === 'quadrat') return `<rect class="${klasse}" x="${r(x - 4)}" y="${r(y - 4)}" width="8" height="8"/>`;
  return `<path class="${klasse}" d="M${r(x)} ${r(y - 5.5)}L${r(x + 5)} ${r(y + 3.5)}H${r(x - 5)}Z"/>`;
}

function legende(reihen, zusatz = []) {
  const bild = (inhalt) => `<svg viewBox="0 0 32 14" width="32" height="14" aria-hidden="true" focusable="false">${inhalt}</svg>`;
  const eintraege = [
    ...reihen.map((s) => `<li class="${s.klasse}">${bild(`${s.linie ? '<path class="linie" d="M1 7H31"/>' : ''}${marke(s.form, 16, 7, false)}`)}${s.name}</li>`),
    ...zusatz.map((z) => `<li class="neutral">${bild(marke('kreis', 16, 7, z.hohl))}${z.name}</li>`),
  ];
  return `<ul class="legende">${eintraege.join('')}</ul>`;
}

const ENTSCHEIDUNG = [{ name: 'gefüllt: übernommen', hohl: false }, { name: 'hohl: verworfen', hohl: true }];

// Ein Diagramm: Achsen, je Reihe Linien, Punkte und Fehlerbalken. Punkte: { x, y, ci, hohl, text, marke }.
function bild({ titel, generationen, bereich, teilung, stellen, reihen, xName = (g) => String(g), null: nullinie = false, hoehe: H = 210 }) {
  const B = 320, links = 40, rechts = 12, oben = 12, unten = 40;
  const breite = B - links - rechts;
  const fach = breite / generationen.length;
  const px = (g, versatz = 0) => links + fach * (generationen.indexOf(g) + 0.5) + versatz;
  const py = (y) => oben + (H - oben - unten) * (bereich[1] - y) / (bereich[1] - bereich[0]);
  const teile = [];
  for (let y = Math.ceil(bereich[0] / teilung - 1e-9) * teilung; y <= bereich[1] + 1e-9; y += teilung) {
    const klasse = nullinie && Math.abs(y) < 1e-9 ? 'null' : 'raster';
    teile.push(`<path class="${klasse}" d="M${links} ${r(py(y))}H${B - rechts}"/>`,
      `<text x="${links - 6}" y="${r(py(y) + 4.5)}" text-anchor="end">${zahl(y, stellen)}</text>`);
  }
  teile.push(`<path class="achse" d="M${links} ${oben}V${H - unten}H${B - rechts}"/>`);
  for (const g of generationen) teile.push(`<text x="${r(px(g))}" y="${H - unten + 17}" text-anchor="middle">${xName(g)}</text>`);
  teile.push(`<text x="${links + breite / 2}" y="${H - 5}" text-anchor="middle">Generation</text>`);
  for (const s of reihen) {
    const inhalt = [];
    // Jeder Abschnitt wird für sich verbunden; zwischen Abschnitten bleibt eine Lücke.
    for (const abschnitt of s.linie ? s.abschnitte ?? [s.punkte] : []) {
      inhalt.push(`<path class="linie" d="${abschnitt.map((p, i) => `${i ? 'L' : 'M'}${r(px(p.x, s.versatz))} ${r(py(p.y))}`).join('')}"/>`);
    }
    for (const p of s.punkte) {
      const x = px(p.x, s.versatz);
      const balken = p.ci === undefined ? ''
        : `<path class="balken" d="M${r(x)} ${r(py(p.y + p.ci))}V${r(py(p.y - p.ci))}M${r(x - 3)} ${r(py(p.y + p.ci))}h6M${r(x - 3)} ${r(py(p.y - p.ci))}h6"/>`;
      inhalt.push(`<g><title>${p.text}</title>${balken}${marke(s.form, x, py(p.y), p.hohl)}</g>`);
      if (p.marke) inhalt.push(`<text class="wert" x="${r(Math.min(x, B - 24))}" y="${r(py(p.y) + (p.marke.unten ? 20 : -10))}" text-anchor="middle">${p.marke.text}</text>`);
    }
    teile.push(`<g class="${s.klasse}">${inhalt.join('')}</g>`);
  }
  return `<svg class="diagramm" viewBox="0 0 ${B} ${H}" role="img" aria-label="${titel}. Die Werte stehen in der Datentabelle.">${teile.join('')}</svg>`;
}

const feld = (titel, svg) => `<div class="feld"><h4>${titel}</h4>${svg}</div>`;
const felder = (...inhalt) => `<div class="felder">${inhalt.join('')}</div>`;

function tabelle(name, kopf, zeilen) {
  return `<details><summary>Datentabelle: ${name}</summary><div class="rollbar" tabindex="0" role="region" aria-label="Datentabelle: ${name}">`
    + `<table><thead><tr>${kopf.map((k) => `<th scope="col">${k}</th>`).join('')}</tr></thead>`
    + `<tbody>${zeilen.map(([erste, ...rest]) => `<tr><th scope="row">${erste}</th>${rest.map((z) => `<td>${z}</td>`).join('')}</tr>`).join('')}</tbody></table></div></details>`;
}

const figur = (id, zusammenfassung, ...inhalt) =>
  `<figure data-testid="diagramm-${id}">${inhalt.join('')}<figcaption>${zusammenfassung}</figcaption></figure>`;
// Die Datentabelle steht unter der Zusammenfassung.
const mitTabelle = (figurHtml, ...tabellen) => figurHtml.replace(/<\/figure>$/, `${tabellen.join('')}</figure>`);

const verworfen = (zeilen) => aufzaehlung(zeilen.filter((z) => z.status === 'verworfen').map((z) => z.netz));
const STATUS = { uebernommen: 'übernommen', verworfen: 'verworfen', ohne_tuersteher: 'vor dem Türsteher' };

function lernkurve(policy) {
  const generationen = policy.map((z) => Number(z.generation));
  const ohne = new Set(policy.filter((z) => z.status === 'ohne_tuersteher').map((z) => Number(z.generation)));
  const xName = (g) => ohne.has(g) ? `${g}*` : String(g);
  const reihe = (spalte, name, klasse, form, format, unten = false) => {
    const punkte = policy.map((z, i) => ({
      x: Number(z.generation), y: Number(z[spalte]), hohl: z.status === 'verworfen',
      text: `${z.netz}, ${name}: ${format(z[spalte])} (${STATUS[z.status]})`,
      marke: i === policy.length - 1 ? { text: format(z[spalte]), unten } : undefined,
    }));
    return {
      klasse, form, name, linie: true, punkte,
      abschnitte: [punkte.filter((p) => ohne.has(p.x)), punkte.filter((p) => !ohne.has(p.x))],
    };
  };
  const verlust = reihe('val_verlust', 'Verlust', 'reihe-a', 'kreis', (w) => zahl(w, 3));
  const ansage = reihe('val_top1_ansage', 'Ansage', 'reihe-a', 'kreis', (w) => prozent(w));
  const karte = reihe('val_top1_karte', 'Karte', 'reihe-b', 'quadrat', (w) => prozent(w), true);
  for (const p of [...ansage.punkte, ...karte.punkte]) p.y *= 100;
  const erst = policy[0], ab = policy.find((z) => z.status !== 'ohne_tuersteher'), ende = policy.at(-1);
  const text = `Gesamtverlust auf den Validierungsdaten: ${zahl(erst.val_verlust, 3)} bei ${erst.netz}, ${zahl(ab.val_verlust, 3)} bei ${ab.netz}, ${zahl(ende.val_verlust, 3)} bei ${ende.netz}. `
    + `Top-1 bei der Ansage: ${prozent(erst.val_top1_ansage)} (${erst.netz}) und ${prozent(ende.val_top1_ansage)} (${ende.netz}); `
    + `beim Ausspielen: ${prozent(erst.val_top1_karte)} und ${prozent(ende.val_top1_karte)}. Verworfen wurden ${verworfen(policy)}. `
    + '* vor Einführung des Türstehers; die Linie setzt dort aus.';
  const y = policy.map((z) => Number(z.val_verlust));
  return mitTabelle(figur('lernkurve', text,
    legende([{ ...verlust, name: 'Verlust' }], ENTSCHEIDUNG),
    felder(feld('Validierungsverlust (kleiner ist besser)', bild({
      titel: 'Validierungsverlust des Policy-Netzes je Generation', generationen, xName, stellen: 2, teilung: 0.05,
      bereich: [Math.floor(Math.min(...y) * 20 - 0.2) / 20, Math.ceil(Math.max(...y) * 20 + 0.2) / 20], reihen: [verlust],
    }))),
    legende([ansage, karte]),
    felder(feld('Top-1 in Prozent (größer ist besser)', bild({
      titel: 'Top-1 des Policy-Netzes für Ansage und Karte je Generation', generationen, xName, stellen: 0, teilung: 10,
      bereich: [40, 90], reihen: [ansage, karte],
    })))),
  tabelle('Policy-Netz', ['Netz', 'Verlust', 'Top-1 Ansage', 'Top-1 Karte', 'Entscheidung'],
    policy.map((z) => [z.netz, zahl(z.val_verlust, 5), prozent(z.val_top1_ansage, 2), prozent(z.val_top1_karte, 2), STATUS[z.status]])));
}

function wertnetz(wert) {
  const generationen = wert.map((z) => Number(z.generation));
  const reihe = {
    klasse: 'reihe-a', form: 'kreis', name: 'RMSE', linie: true,
    punkte: wert.map((z, i) => ({
      x: Number(z.generation), y: Number(z.rmse_punkte), hohl: z.status === 'verworfen',
      text: `${z.netz}: ${zahl(z.rmse_punkte, 2)} Punkte (${STATUS[z.status]})`,
      marke: i === 0 || i === wert.length - 1 ? { text: zahl(z.rmse_punkte, 2) } : undefined,
    })),
  };
  const erst = wert[0], ende = wert.at(-1), genutzt = wert.filter((z) => z.status === 'uebernommen').at(-1);
  const [nMin, nMax] = von(wert.map((z) => Number(z.rmse_naiv)));
  const text = `Mittlerer Fehler (RMSE) in Punkten: ${zahl(erst.rmse_punkte, 2)} bei ${erst.netz}, ${zahl(ende.rmse_punkte, 2)} bei ${ende.netz}. `
    + `Wer immer den Mittelwert vorhersagt, liegt auf denselben Daten bei ${zahl(nMin, 2)} bis ${zahl(nMax, 2)}. `
    + `Verworfen wurde ${verworfen(wert)}; zuletzt übernommen ist ${genutzt.netz} mit ${zahl(genutzt.rmse_punkte, 2)}. Die Achse beginnt nicht bei null.`;
  const y = reihe.punkte.map((p) => p.y);
  return mitTabelle(figur('wertnetz', text,
    legende([reihe], ENTSCHEIDUNG),
    felder(feld('RMSE in Punkten (kleiner ist besser)', bild({
      titel: 'RMSE des Wertnetzes je Generation', generationen, stellen: 1, teilung: 0.5,
      bereich: [Math.floor(Math.min(...y) * 2 - 0.4) / 2, Math.ceil(Math.max(...y) * 2 + 0.4) / 2], reihen: [reihe],
    })))),
  tabelle('Wertnetz', ['Netz', 'RMSE', 'Mittelwert-Vorhersage', 'Entscheidung'],
    wert.map((z) => [z.netz, zahl(z.rmse_punkte, 3), zahl(z.rmse_naiv, 2), STATUS[z.status]])));
}

const zelle = (z) => `${plus(z.differenz, 2)}<br><span>±${zahl(z.ci95, 2)}</span>`;

// Gleiche Achse für alle Teilbilder, damit sie sich vergleichen lassen.
function achse(zeilen, teilung) {
  const [min, max] = von(zeilen.flatMap((z) => [Number(z.differenz) - Number(z.ci95), Number(z.differenz) + Number(z.ci95)]));
  return [Math.floor(Math.min(min, 0) / teilung) * teilung, Math.ceil(Math.max(max, 0) / teilung) * teilung];
}

function tuersteher(tuer) {
  const generationen = [...new Set(tuer.map((z) => Number(z.generation)))];
  const arten = [
    { klasse: 'reihe-a', form: 'kreis', versatz: -13 },
    { klasse: 'reihe-b', form: 'quadrat', versatz: 0 },
    { klasse: 'reihe-c', form: 'dreieck', versatz: 13 },
  ].map((a, i) => ({ ...a, name: KOMBINATIONEN[i] }));
  const bereich = achse(tuer, 1);
  const teilbilder = SPIELER.map((n) => feld(`${n} Spieler`, bild({
    titel: `Türsteher bei ${n} Spielern: Differenz je Generation und Paarung`, generationen, bereich, teilung: 1, stellen: 0, null: true,
    reihen: arten.map((a) => ({
      ...a,
      punkte: tuer.filter((z) => z.spieler === n && z.kombination === a.name).map((z) => ({
        x: Number(z.generation), y: Number(z.differenz), ci: Number(z.ci95), hohl: z.gewaehlt !== 'ja',
        text: `Generation ${z.generation}, ${n} Spieler, ${a.name}: ${plus(z.differenz, 2)} ±${zahl(z.ci95, 2)} (${z.gewaehlt === 'ja' ? 'übernommen' : 'verworfen'})`,
      })),
    })),
  })));
  const gewaehlt = tuer.filter((z) => z.gewaehlt === 'ja');
  const ueber = (z) => Number(z.differenz) - Number(z.ci95) > 0;
  const unter = (z) => Number(z.differenz) + Number(z.ci95) < 0;
  const wahl = generationen.map((g) => `Generation ${g}: ${gewaehlt.find((z) => Number(z.generation) === g).kombination}`);
  const text = `Übernommene Paarungen (Policy-Netz/Wertnetz): ${aufzaehlung(wahl)}. `
    + `Von den ${gewaehlt.length} Intervallen der übernommenen Paarungen liegen ${gewaehlt.filter(ueber).length} vollständig über null und `
    + `${gewaehlt.filter(unter).length} vollständig darunter; die übrigen schließen null ein. Von allen ${tuer.length} Intervallen liegen `
    + `${tuer.filter(ueber).length} vollständig über und ${tuer.filter(unter).length} vollständig unter null.`;
  const zeilen = generationen.flatMap((g) => KOMBINATIONEN.map((k) => {
    const z = SPIELER.map((n) => tuer.find((e) => Number(e.generation) === g && e.kombination === k && e.spieler === n));
    return [`${g}: ${k}<br><span>${z[0].gewaehlt === 'ja' ? 'übernommen' : 'verworfen'}</span>`, ...z.map(zelle)];
  }));
  return mitTabelle(figur('tuersteher', text, legende(arten, ENTSCHEIDUNG), felder(...teilbilder)),
    tabelle('Türsteher', ['Gen.', ...SPIELER.map((n) => `${n} Sp.`)], zeilen));
}

const GEGNER = [
  { feld: 'Heuristik', klasse: 'reihe-a', form: 'kreis', versatz: -6 },
  { feld: 'Suche 400', klasse: 'reihe-b', form: 'quadrat', versatz: 6 },
];

function liga(zeilen) {
  const generationen = [...new Set(zeilen.map((z) => Number(z.generation)))];
  const arten = GEGNER.map((a) => ({ ...a, name: `Feld: ${a.feld}`, linie: true }));
  const bereich = achse(zeilen, 5);
  const teilbilder = SPIELER.map((n) => feld(`${n} Spieler`, bild({
    titel: `Liga bei ${n} Spielern: Engine minus Feld je Generation`, generationen, bereich, teilung: 5, stellen: 0, null: true, hoehe: 270,
    reihen: arten.map((a) => ({
      ...a,
      punkte: zeilen.filter((z) => z.spieler === n && z.feld === a.feld).map((z) => ({
        x: Number(z.generation), y: Number(z.differenz), ci: Number(z.ci95), hohl: false,
        text: `Generation ${z.generation}, ${n} Spieler, ${a.name}: ${plus(z.differenz, 2)} ±${zahl(z.ci95, 2)}`,
      })),
    })),
  })));
  const ende = generationen.at(-1);
  const saetze = arten.map((a) => {
    const eigene = zeilen.filter((z) => z.feld === a.feld);
    const [min, max] = von(eigene.map((z) => Number(z.differenz)));
    const sicher = eigene.filter((z) => Number(z.differenz) - Number(z.ci95) > 0).length;
    const zuletzt = SPIELER.map((n) => plus(eigene.find((z) => z.spieler === n && Number(z.generation) === ende).differenz, 1));
    return `Gegen ${a.feld === 'Heuristik' ? 'die Heuristik' : 'die Suche mit 400 Welten'} liegt der Abstand zwischen ${plus(min, 1)} und ${plus(max, 1)} Punkten pro Runde; `
      + `bei ${sicher} von ${eigene.length} Messungen liegt das ganze Intervall über null. In Generation ${ende}: ${aufzaehlung(zuletzt)} bei 3, 4, 5 und 6 Spielern.`;
  });
  const tab = generationen.flatMap((g) => arten.map((a) => {
    const z = SPIELER.map((n) => zeilen.find((e) => Number(e.generation) === g && e.feld === a.feld && e.spieler === n));
    return [`${g}: ${a.feld}<br><span>${z[0].policy_netz} + ${z[0].wertnetz}</span>`, ...z.map(zelle)];
  }));
  return mitTabelle(figur('liga', saetze.join(' '), legende(arten), felder(...teilbilder)),
    tabelle('Liga', ['Gen.', ...SPIELER.map((n) => `${n} Sp.`)], tab));
}

function ansagen(zeilen) {
  const generationen = [...new Set(zeilen.map((z) => Number(z.generation)))];
  const seiten = [
    { spalte: 'treffer_engine', name: 'Engine', klasse: 'reihe-a', form: 'kreis', versatz: -4, linie: true },
    { spalte: 'treffer_feld', name: 'Feld', klasse: 'reihe-b', form: 'quadrat', versatz: 4, linie: true },
  ];
  const [min, max] = von(zeilen.flatMap((z) => [Number(z.treffer_engine), Number(z.treffer_feld)]));
  const bereich = [Math.floor(min / 10) * 10, Math.ceil(max / 10) * 10];
  const gruppen = GEGNER.map(({ feld: gegner }) => `<h3>Gegen das Feld: ${gegner}</h3>` + felder(...SPIELER.map((n) => feld(`${n} Spieler`, bild({
    titel: `Ansagegenauigkeit bei ${n} Spielern gegen das Feld ${gegner}`, generationen, bereich, teilung: 10, stellen: 0,
    reihen: seiten.map((s) => ({
      ...s,
      punkte: zeilen.filter((z) => z.spieler === n && z.feld === gegner).map((z) => ({
        x: Number(z.generation), y: Number(z[s.spalte]), hohl: false,
        text: `Generation ${z.generation}, ${n} Spieler, ${s.name}: ${zahl(z[s.spalte], 2)} %`,
      })),
    })),
  })))));
  const saetze = GEGNER.map(({ feld: gegner }) => {
    const eigene = zeilen.filter((z) => z.feld === gegner);
    const vorn = eigene.filter((z) => Number(z.treffer_engine) > Number(z.treffer_feld)).length;
    const bereichVon = (spalte) => von(eigene.map((z) => Number(z[spalte]))).map((w) => zahl(w, 1)).join(' bis ');
    return `Feld ${gegner}: Die Engine traf ihre Ansage in ${bereichVon('treffer_engine')} % der Runden, das Feld in ${bereichVon('treffer_feld')} %; `
      + `in ${vorn} von ${eigene.length} Messungen lag die Engine vorn.`;
  });
  const tab = generationen.flatMap((g) => GEGNER.flatMap(({ feld: gegner }) => seiten.map((s) => [
    `${g}: ${gegner}<br><span>${s.name}</span>`,
    ...SPIELER.map((n) => `${zahl(zeilen.find((e) => Number(e.generation) === g && e.feld === gegner && e.spieler === n)[s.spalte], 2)} %`),
  ])));
  return mitTabelle(figur('ansagen', `${saetze.join(' ')} Die Achsen beginnen nicht bei null.`, legende(seiten), ...gruppen),
    tabelle('Ansagegenauigkeit', ['Gen.', ...SPIELER.map((n) => `${n} Sp.`)], tab));
}

export function diagramme(ordner) {
  const zeilen = lies(ordner, 'liga.csv');
  return {
    lernkurve: lernkurve(lies(ordner, 'policy.csv')),
    wertnetz: wertnetz(lies(ordner, 'wertnetz.csv')),
    tuersteher: tuersteher(lies(ordner, 'tuersteher.csv')),
    liga: liga(zeilen),
    ansagen: ansagen(zeilen),
  };
}

// Ersetzt jede Marke <!--diagramm:name--> in der Seite; jedes Diagramm muss genau einmal vorkommen.
export function setzeEin(html, ordner) {
  const offen = new Map(Object.entries(diagramme(ordner)));
  const seite = html.replace(/<!--diagramm:(\w+)-->/g, (_, name) => {
    const inhalt = offen.get(name);
    if (!inhalt) throw new Error(`Unbekanntes oder doppeltes Diagramm: ${name}`);
    offen.delete(name);
    return inhalt;
  });
  if (offen.size) throw new Error(`Diagramme ohne Platz auf der Seite: ${[...offen.keys()].join(', ')}`);
  return seite;
}
