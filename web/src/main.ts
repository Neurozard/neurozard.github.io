import './stil.css';
import { ersetze, h } from './dom';
import { DAUER, lade } from './einstellungen';
import { Engine } from './engine';
import { oeffneFenster, rueckfrage, schliesseAlle } from './fenster';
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

const seitenKnopf = (s: (typeof SEITEN)[number], vorher?: () => void) => h('button', {
  type: 'button', 'data-testid': `seite-${s.id}`, 'data-fokus': `seite-${s.id}`,
  onclick: () => {
    vorher?.();
    oeffneSeite(s);
  },
}, s.titel);

// Im Spiel gibt es oben nur „Regeln“ und „Menü“; sie stehen in der Statuszeile des Tischs.
function spielKnoepfe(): HTMLElement[] {
  const menue = () => {
    const fenster = oeffneFenster('Menü', 'menuefenster', (zu) => [
      h('button', {
        type: 'button', 'data-testid': 'beenden',
        onclick: () => {
          zu();
          void rueckfrage({
            titel: 'Partie beenden?', text: 'Die laufende Partie wird verworfen.', ja: 'Beenden', nein: 'Weiterspielen',
          }).then((ja) => {
            if (!ja) return;
            spielstand.loesche();
            start();
          });
        },
      }, 'Beenden'),
      ...SEITEN.filter((s) => s.id !== 'regeln').map((s) => seitenKnopf(s, () => fenster.close())),
    ]);
  };
  return [
    seitenKnopf(SEITEN.find((s) => s.id === 'regeln')!),
    h('button', { type: 'button', 'data-testid': 'menue', 'data-fokus': 'menue', onclick: menue }, 'Menü'),
  ];
}

function start(): void {
  verlasse();
  schliesseAlle();
  document.body.classList.remove('im-spiel');
  ersetze(kopf, h('nav', { 'aria-label': 'Seiten' }, ...SEITEN.map((s) => seitenKnopf(s))));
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

function spiel(gespeichert?: spielstand.Gespeichert, gleiche?: { spieler: number; stufe: spielstand.Gespeichert['stufe'] }): void {
  verlasse();
  schliesseAlle();
  document.body.classList.add('im-spiel');
  ersetze(kopf);
  const pause = schalter.get('pause');
  const spieler = gespeichert?.spieler ?? gleiche?.spieler ?? einstellungen.spieler;
  const stufe = gespeichert?.stufe ?? gleiche?.stufe ?? einstellungen.stufe;
  const tisch = new Tisch(inhalt, engine, {
    spieler,
    stufe,
    seed: schalter.get('seed') ?? zufallsSeed(),
    dauer: pause === null ? DAUER[einstellungen.tempo] : Number(pause),
    verlassen: start,
    // Gleiche Spielerzahl und Gegner wie eben.
    nochmal: () => spiel(undefined, { spieler, stufe }),
    knoepfe: spielKnoepfe,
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
