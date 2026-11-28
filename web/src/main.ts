import './stil.css';
import { ersetze, h } from './dom';
import { DAUER, lade } from './einstellungen';
import { Engine } from './engine';
import { SEITEN, oeffneSeite } from './seiten';
import * as spielstand from './spielstand';
import { zeigeStart } from './start';
import { Tisch } from './tisch';

// Schalter für Tests und Fehlersuche: ?seed=12 (feste Partie), ?pause=0 (Anzeigedauer in ms), ?simd=0 (Build ohne SIMD).
const schalter = new URLSearchParams(location.search);

const kopf = document.getElementById('kopf')!;
const inhalt = document.getElementById('inhalt')!;
const einstellungen = lade();
const engine = new Engine(schalter.get('simd') === '0');
const bereit = engine.sende({ typ: 'engine' }).then((r) => ({ ok: r.ok, text: r.fehler?.text }));
void engine.ladeModelle();

let verlasse: () => void = () => {};
// Hinweis für die nächste Startseite (kaputter Spielstand)
let hinweis: string | null = null;

function zufallsSeed(): string {
  const [a, b] = crypto.getRandomValues(new Uint32Array(2));
  return ((BigInt(a) << 32n) | BigInt(b)).toString();
}

function maleKopf(imSpiel: boolean): void {
  ersetze(kopf, h('nav', { 'aria-label': 'Seiten' },
    imSpiel
      ? h('button', {
        type: 'button', 'data-testid': 'beenden',
        onclick: () => {
          if (!confirm('Die laufende Partie beenden?')) return;
          spielstand.loesche();
          start();
        },
      }, 'Beenden')
      : null,
    ...SEITEN.map((s) => h('button', { type: 'button', 'data-testid': `seite-${s.id}`, onclick: () => oeffneSeite(s) }, s.titel))));
}

function start(): void {
  verlasse();
  maleKopf(false);
  const gelesen = spielstand.lies();
  if (gelesen.art === 'kaputt') hinweis = spielstand.KAPUTT;
  verlasse = zeigeStart(inhalt, engine, bereit, einstellungen, () => spiel(), {
    gespeichert: gelesen.art === 'da' ? gelesen.gespeichert : null,
    hinweis,
    setzeFort: spiel,
  });
  hinweis = null;
  scrollTo(0, 0);
}

function spiel(gespeichert?: spielstand.Gespeichert): void {
  verlasse();
  maleKopf(true);
  const pause = schalter.get('pause');
  const tisch = new Tisch(inhalt, engine, {
    spieler: gespeichert?.spieler ?? einstellungen.spieler,
    stufe: gespeichert?.stufe ?? einstellungen.stufe,
    seed: schalter.get('seed') ?? zufallsSeed(),
    dauer: pause === null ? DAUER[einstellungen.tempo] : Number(pause),
    verlassen: start,
    stand: gespeichert?.stand,
    bestaetigt: gespeichert?.bestaetigt,
    standKaputt: () => {
      hinweis = spielstand.KAPUTT;
      start();
    },
  });
  verlasse = () => tisch.beende();
  scrollTo(0, 0);
  void tisch.spiele();
}

start();

// /#info, /#datenschutz und /#regeln öffnen die Seite direkt, etwa aus der Auswertung. Danach fällt die Marke weg,
// damit ein Neuladen nicht wieder den Dialog zeigt.
const direkt = SEITEN.find((s) => `#${s.id}` === location.hash);
if (direkt) {
  history.replaceState(null, '', location.pathname + location.search);
  oeffneSeite(direkt);
}
