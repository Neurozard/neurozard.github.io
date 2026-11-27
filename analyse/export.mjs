// Schreibt bereinigte Messdaten aus dem Trainings-Repo nach analyse/daten/:  node analyse/export.mjs <Pfad zum Repo>
// Ausgegeben werden nur die hier genannten Spalten; jeder Wert muss zum Muster seiner Spalte passen.
// Die Ausgabe hängt allein vom Inhalt der Quellen ab (kein Zeitstempel, feste Reihenfolge).
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

// Trainingsläufe je Generation. Eine Datei kann mehrere Läufe hintereinander enthalten; „lauf“ zählt sie ab 1.
// fit-2026-11-20.csv enthält davor einen Kurztest und einen Vergleichslauf, die zu keiner Generation gehören.
const LAEUFE = [
  { generation: 1, datum: '2026-11-20', datei: 'logs/fit-2026-11-20.csv', lauf: 3, von: 3, epochen: 10 },
  { generation: 2, datum: '2026-11-22', datei: 'logs/fit-2026-11-22.csv', lauf: 1, von: 1, epochen: 10 },
  { generation: 3, datum: '2026-11-23', datei: 'logs/train/fit-2026-11-23.csv', lauf: 1, von: 1, epochen: 4 },
  { generation: 4, datum: '2026-11-24', datei: 'logs/train/fit-2026-11-24.csv', lauf: 1, von: 1, epochen: 3 },
  { generation: 5, datum: '2026-11-25', datei: 'logs/train/fit-2026-11-25.csv', lauf: 1, von: 1, epochen: 2 },
  { generation: 6, datum: '2026-11-26', datei: 'logs/train/fit-2026-11-26.csv', lauf: 1, von: 1, epochen: 2 },
  { generation: 7, datum: '2026-11-27', datei: 'logs/train/fit-2026-11-27.csv', lauf: 1, von: 1, epochen: 2 },
];
// Letzte Generation des Stands spezialist-v1; spätere Zeilen der Quellen bleiben außen vor.
const LETZTE = 7;
const SPIELER = ['3', '4', '5', '6'];
const KOMBINATIONEN = ['neu/neu', 'neu/alt', 'alt/neu'];
const FELDER = { Heuristik: 'Heuristik', 'Such 400': 'Suche 400' };

const GANZ = /^\d+$/;
const ZAHL = /^-?\d+(\.\d+)?$/;
const DATUM = /^\d{4}-\d{2}-\d{2}$/;
const eins = (...werte) => new RegExp(`^(${werte.join('|')})$`);
const NETZ = /^gen\d{3}$/;
const WERTNETZ = /^wert\d{3}$/;

// Positivliste: je Datei die Spalten mit Muster und Bedeutung.
const TABELLEN = {
  'policy.csv': {
    quellen: 'logs/fit-2026-11-20.csv, logs/fit-2026-11-22.csv, logs/train/fit-*.csv (je Lauf die letzte Epoche); Entscheidung aus logs/train/genNNN/bericht.md',
    spalten: {
      generation: [GANZ, 'Nummer der Generation, in der das Policy-Netz trainiert wurde.'],
      datum: [DATUM, 'Tag des Trainingslaufs.'],
      netz: [NETZ, 'Name des Policy-Netzes.'],
      epochen: [GANZ, 'Zahl der Durchläufe durch die Trainingsdaten.'],
      beispiele: [GANZ, 'Im Lauf gesehene Trainingsbeispiele, über alle Epochen gezählt.'],
      val_verlust: [ZAHL, 'Gesamtverlust auf den Validierungsdaten des Laufs nach der letzten Epoche (kleiner ist besser).'],
      val_top1_ansage: [ZAHL, 'Anteil (0 bis 1) der Validierungs-Ansagen, bei denen die erste Wahl des Netzes der ersten Wahl der Suche entspricht.'],
      val_top1_karte: [ZAHL, 'Derselbe Anteil für das Ausspielen von Karten.'],
      status: [eins('uebernommen', 'verworfen', 'ohne_tuersteher'), 'Entscheidung des Türstehers über dieses Netz; ohne_tuersteher gilt für die Generationen vor dem Türsteher.'],
    },
  },
  'wertnetz.csv': {
    quellen: 'logs/train/verlauf.csv (RMSE), logs/train/genNNN/bericht.md (naiver Vergleichswert, Entscheidung)',
    spalten: {
      generation: [GANZ, 'Nummer der Generation, in der das Wertnetz trainiert wurde.'],
      datum: [DATUM, 'Tag der Generation.'],
      netz: [WERTNETZ, 'Name des Wertnetzes.'],
      rmse_punkte: [ZAHL, 'Wurzel des mittleren quadratischen Fehlers der vorhergesagten Rundenpunkte auf den Validierungsdaten, in Punkten.'],
      rmse_naiv: [ZAHL, 'Derselbe Fehler, wenn immer der Mittelwert der Trainingsdaten vorhergesagt wird.'],
      status: [eins('uebernommen', 'verworfen'), 'Entscheidung des Türstehers über dieses Netz.'],
    },
  },
  'tuersteher.csv': {
    quellen: 'logs/train/genNNN/bericht.md (Tabelle „Türsteher“), gegengeprüft mit logs/train/verlauf.csv',
    spalten: {
      generation: [GANZ, 'Nummer der geprüften Generation.'],
      datum: [DATUM, 'Tag der Generation.'],
      kombination: [eins(...KOMBINATIONEN), 'Geprüfte Paarung Policy-Netz/Wertnetz; „neu“ stammt aus dieser Generation, „alt“ aus der bisherigen Engine.'],
      spieler: [GANZ, 'Zahl der Spieler am Tisch.'],
      verteilungen: [GANZ, 'Zahl der gespielten Kartenverteilungen je Spielerzahl.'],
      differenz: [ZAHL, 'Punkte pro Runde der Plätze mit der neuen Paarung minus die der bisherigen Engine.'],
      ci95: [ZAHL, 'Halbe Breite des 95-%-Intervalls der Differenz.'],
      gewaehlt: [eins('ja', 'nein'), 'Ob diese Paarung übernommen wurde.'],
    },
  },
  'liga.csv': {
    quellen: 'logs/train/liga.csv (nur die Felder Heuristik und Such 400)',
    spalten: {
      generation: [GANZ, 'Generation, nach deren Entscheidung gemessen wurde.'],
      datum: [DATUM, 'Tag der Messung.'],
      policy_netz: [NETZ, 'Policy-Netz der gemessenen Engine.'],
      wertnetz: [WERTNETZ, 'Wertnetz der gemessenen Engine.'],
      feld: [eins(...Object.values(FELDER)), 'Gegner auf allen übrigen Plätzen: die Heuristik oder die Suche mit 400 Welten ohne Netze.'],
      spieler: [GANZ, 'Zahl der Spieler am Tisch.'],
      verteilungen: [GANZ, 'Zahl der gespielten Kartenverteilungen.'],
      differenz: [ZAHL, 'Punkte pro Runde der Engine minus die des Felds.'],
      ci95: [ZAHL, 'Halbe Breite des 95-%-Intervalls der Differenz.'],
      treffer_engine: [ZAHL, 'Anteil der Runden in Prozent, in denen die Engine ihre Ansage genau getroffen hat.'],
      treffer_feld: [ZAHL, 'Derselbe Anteil für die Plätze des Felds.'],
    },
  },
};

function pruefe(bedingung, text) {
  if (!bedingung) throw new Error(text);
}

const nr = (g) => String(g).padStart(3, '0');

function leser(quelle) {
  const text = (datei) => readFileSync(path.join(quelle, datei), 'utf-8').replace(/\r\n/g, '\n');
  const csv = (datei) => {
    const [kopf, ...zeilen] = text(datei).trim().split('\n').map((z) => z.split(','));
    return zeilen.map((z) => {
      pruefe(z.length === kopf.length, `${datei}: Zeile mit ${z.length} statt ${kopf.length} Feldern.`);
      return Object.fromEntries(kopf.map((name, i) => [name, z[i]]));
    });
  };
  return { text, csv };
}

// Zerlegt eine fit-Datei in ihre Läufe: Ein Lauf beginnt, wo die Epochenzählung neu anfängt.
function laeufe(zeilen) {
  const teile = [];
  for (const z of zeilen) {
    if (z.epoch === '1') teile.push([]);
    teile.at(-1).push(z);
  }
  return teile;
}

function bericht(text, generation) {
  const treffe = (muster, was) => {
    const m = text.match(muster);
    pruefe(m, `Bericht gen${nr(generation)}: ${was} nicht gefunden.`);
    return m;
  };
  const status = (datei) => {
    const m = treffe(new RegExp(`^- \`models/${datei}\\.wznn\` – (übernommen|verworfen)$`, 'm'), `Entscheidung zu ${datei}`);
    return m[1] === 'übernommen' ? 'uebernommen' : 'verworfen';
  };
  const tuer = treffe(/^## Türsteher\n(.*?)^## /ms, 'Abschnitt Türsteher')[1];
  const verteilungen = treffe(/(\d+) Verteilungen je Spielerzahl/, 'Zahl der Verteilungen')[1];
  const zellen = [];
  const gefunden = [];
  for (const zeile of tuer.split('\n')) {
    const m = zeile.match(/^\| (neu\/neu|neu\/alt|alt\/neu)( \*\*\(übernommen\)\*\*)? \|(.*)$/);
    if (!m) continue;
    gefunden.push(m[1]);
    const felder = m[3].split('|').map((f) => f.trim());
    SPIELER.forEach((spieler, i) => {
      const w = felder[i].match(/^([+-]?\d+\.\d+) ±(\d+\.\d+)$/);
      pruefe(w, `Bericht gen${nr(generation)}: Zelle „${felder[i]}“ nicht lesbar.`);
      zellen.push({ kombination: m[1], spieler, verteilungen, differenz: w[1].replace(/^\+/, ''), ci95: w[2], gewaehlt: m[2] ? 'ja' : 'nein' });
    });
  }
  pruefe(gefunden.join() === KOMBINATIONEN.join(), `Bericht gen${nr(generation)}: Kombinationen ${gefunden.join()}.`);
  const rmse = treffe(/RMSE (\d+\.\d+) Punkte \(naiv (\d+\.\d+),/, 'RMSE');
  return { status, zellen, rmse: rmse[1], naiv: rmse[2] };
}

export function exportiere(quelle, ziel) {
  const { text, csv } = leser(quelle);
  const verlauf = csv('logs/train/verlauf.csv').filter((z) => Number(z.generation) <= LETZTE);
  const berichte = new Map(verlauf.map((z) => [Number(z.generation),
    bericht(text(`logs/train/gen${nr(z.generation)}/bericht.md`), Number(z.generation))]));

  const policy = LAEUFE.map(({ generation, datum, datei, lauf, von, epochen }) => {
    const teile = laeufe(csv(datei));
    pruefe(teile.length === von && teile[lauf - 1].length === epochen,
      `${datei}: Läufe mit ${teile.map((t) => t.length).join(', ')} Epochen passen nicht zur Zuordnung.`);
    const z = teile[lauf - 1].at(-1);
    const b = berichte.get(generation);
    const v = verlauf.find((e) => Number(e.generation) === generation);
    if (v) pruefe(v.fit_policy_val === z.val_total && v.datum === datum, `${datei} passt nicht zu verlauf.csv, Generation ${generation}.`);
    return {
      generation: String(generation), datum, netz: `gen${nr(generation)}`, epochen: z.epoch, beispiele: z.examples,
      val_verlust: z.val_total, val_top1_ansage: z.val_top1_bid, val_top1_karte: z.val_top1_play,
      status: b ? b.status(`gen${nr(generation)}`) : 'ohne_tuersteher',
    };
  });

  const wertnetz = verlauf.map((v) => {
    const b = berichte.get(Number(v.generation));
    pruefe(Math.abs(Number(v.fit_wert_rmse) - Number(b.rmse)) <= 0.0051, `RMSE von Generation ${v.generation} widerspricht dem Bericht.`);
    const netz = `wert${nr(v.generation)}`;
    return { generation: v.generation, datum: v.datum, netz, rmse_punkte: v.fit_wert_rmse, rmse_naiv: b.naiv, status: b.status(netz) };
  });

  const tuersteher = verlauf.flatMap((v) => {
    const zellen = berichte.get(Number(v.generation)).zellen;
    const gewaehlt = zellen.filter((z) => z.gewaehlt === 'ja');
    pruefe(gewaehlt.length === 4 && gewaehlt[0].kombination === v.kombination
      && gewaehlt.every((z) => Math.abs(Number(z.differenz) - Number(v[`d${z.spieler}`])) <= 0.0051),
    `Türsteher von Generation ${v.generation} widerspricht verlauf.csv.`);
    return zellen.map((z) => ({ generation: v.generation, datum: v.datum, ...z }));
  });

  const liga = csv('logs/train/liga.csv')
    .filter((z) => Number(z.generation) <= LETZTE && Object.hasOwn(FELDER, z.feld))
    .map((z) => ({ ...z, feld: FELDER[z.feld], policy_netz: z.policy.replace(/\.wznn$/, ''), wertnetz: z.wert.replace(/\.wznn$/, '') }));
  pruefe(liga.length === verlauf.length * Object.keys(FELDER).length * SPIELER.length, `liga.csv: ${liga.length} Zeilen.`);

  mkdirSync(ziel, { recursive: true });
  const daten = { 'policy.csv': policy, 'wertnetz.csv': wertnetz, 'tuersteher.csv': tuersteher, 'liga.csv': liga };
  const doku = [
    '# Quellen der Messdaten', '',
    'Erzeugt von `analyse/export.mjs` aus den Protokollen des Trainings; nicht von Hand ändern.',
    `Stand: spezialist-v1, Generationen bis gen${nr(LETZTE)}, letzte Messung ${policy.at(-1).datum}.`,
    'Die Pfade unter „Quelle“ sind relativ zum Trainings-Repo, das nicht öffentlich ist.',
    'Verworfene Netze sind enthalten und in der Spalte `status` oder `gewaehlt` gekennzeichnet.',
  ];
  for (const [name, { quellen, spalten }] of Object.entries(TABELLEN)) {
    const zeilen = daten[name].map((zeile) => Object.entries(spalten).map(([spalte, [muster]]) => {
      const wert = zeile[spalte];
      pruefe(typeof wert === 'string' && muster.test(wert), `${name}: Spalte ${spalte} hat den unerwarteten Wert „${wert}“.`);
      return wert;
    }).join(','));
    writeFileSync(path.join(ziel, name), `${Object.keys(spalten).join(',')}\n${zeilen.join('\n')}\n`);
    doku.push('', `## ${name}`, '', `Quelle: ${quellen}`, '', '| Spalte | Bedeutung |', '| --- | --- |',
      ...Object.entries(spalten).map(([spalte, [, bedeutung]]) => `| \`${spalte}\` | ${bedeutung} |`));
  }
  writeFileSync(path.join(ziel, 'QUELLEN.md'), `${doku.join('\n')}\n`);
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  if (process.argv.length !== 3) {
    console.error('Aufruf: node analyse/export.mjs <Pfad zum Trainings-Repo>');
    process.exit(2);
  }
  exportiere(path.resolve(process.argv[2]), fileURLToPath(new URL('daten', import.meta.url)));
}
