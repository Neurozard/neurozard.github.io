import { ersetze, h } from './dom';
import { SPIELERZAHLEN, STUFEN, TEMPI, speichere, type Einstellungen } from './einstellungen';
import type { Engine } from './engine';
import * as spielstand from './spielstand';

const STUFEN_TEXT: Record<Einstellungen['stufe'], string> = {
  leicht: 'Die Bots spielen nach festen Faustregeln.',
  mittel: 'Die Bots entscheiden mit einem neuronalen Netz.',
  schwer: 'Netz und Vorausberechnung; je langsamer das Tempo, desto länger denken die Bots (0,5 bis 1,5 Sekunden).',
};

const MB = (bytes: number) => (bytes / 1e6).toLocaleString('de-DE', { minimumFractionDigits: 1, maximumFractionDigits: 1 });

export interface Fortsetzen {
  gespeichert: spielstand.Gespeichert | null;
  hinweis: string | null;
  setzeFort: (g: spielstand.Gespeichert) => void;
}

export function zeigeStart(
  ziel: HTMLElement,
  engine: Engine,
  bereit: Promise<{ ok: boolean; text?: string }>,
  einstellungen: Einstellungen,
  starte: () => void,
  fortsetzen: Fortsetzen,
): () => void {
  let engineStand: { ok: boolean; text?: string } | null = null;
  let { gespeichert } = fortsetzen;

  function gruppe<K extends keyof Einstellungen>(schluessel: K, titel: string, werte: readonly Einstellungen[K][]): HTMLElement {
    return h('fieldset', {}, h('legend', {}, titel),
      h('div', { class: 'wahl' }, ...werte.map((w) => {
        const eingabe = h('input', {
          type: 'radio', name: schluessel, value: w, checked: einstellungen[schluessel] === w, 'data-fokus': `${schluessel}-${w}`,
        });
        eingabe.addEventListener('change', () => {
          einstellungen[schluessel] = w;
          speichere(einstellungen);
          male();
        });
        return h('label', {}, eingabe, h('span', {}, String(w)));
      })),
      schluessel === 'stufe' ? h('p', { class: 'hinweis' }, STUFEN_TEXT[einstellungen.stufe]) : null);
  }

  const formular = h('div', {});
  const modelle = h('div', { class: 'modelle', 'data-testid': 'modelle' });
  const fuss = h('div', {});

  function maleModelle(): void {
    const m = engine.modelle;
    if (m.stand === 'laedt') {
      let balken = modelle.querySelector('progress');
      if (!balken) {
        ersetze(modelle, h('label', {}, h('span', {}), h('progress', {})));
        balken = modelle.querySelector('progress')!;
      }
      balken.max = m.gesamt;
      balken.value = m.geladen;
      balken.previousElementSibling!.textContent =
        `Modelle für „mittel“ und „schwer“ werden geladen: ${MB(m.geladen)} von ${MB(m.gesamt)} MB`;
    } else if (m.stand === 'bereit') {
      ersetze(modelle, h('p', { class: 'hinweis' }, 'Alle Stufen sind bereit.'));
    } else {
      ersetze(modelle,
        h('p', { class: 'fehler', role: 'alert' },
          `Die Modelle für „mittel“ und „schwer“ konnten nicht geladen werden. „leicht“ ist spielbar. Grund: ${m.text}`),
        h('button', { type: 'button', onclick: () => void engine.ladeModelle() }, 'Erneut versuchen'));
    }
  }

  function maleFuss(): void {
    const stufe = gespeichert?.stufe ?? einstellungen.stufe;
    const wartet = stufe !== 'leicht' && engine.modelle.stand !== 'bereit';
    const engineFehler = engineStand && !engineStand.ok
      ? h('p', { class: 'fehler', role: 'alert' }, `Die Engine ließ sich nicht laden: ${engineStand.text}`)
      : null;
    if (gespeichert) {
      const g = gespeichert;
      ersetze(fuss, engineFehler,
        h('button', {
          type: 'button', class: 'haupt', 'data-testid': 'fortsetzen', 'data-fokus': 'fortsetzen',
          disabled: !engineStand?.ok || wartet, onclick: () => fortsetzen.setzeFort(g),
        }, 'Partie fortsetzen'),
        h('button', {
          type: 'button', 'data-testid': 'neue-partie', 'data-fokus': 'neue-partie',
          onclick: () => {
            if (!confirm('Die angefangene Partie verwerfen?')) return;
            spielstand.loesche();
            gespeichert = null;
            male();
          },
        }, 'Neue Partie'),
        wartet && engine.modelle.stand === 'laedt'
          ? h('p', { class: 'hinweis' }, 'Die Partie geht weiter, sobald die Modelle geladen sind.')
          : null);
      return;
    }
    ersetze(fuss, engineFehler,
      h('button', {
        type: 'button', class: 'haupt', 'data-testid': 'starten', 'data-fokus': 'starten',
        disabled: !engineStand?.ok || wartet, onclick: starte,
      }, 'Spiel starten'),
      wartet && engine.modelle.stand === 'laedt'
        ? h('p', { class: 'hinweis' }, 'Diese Stufe startet, sobald die Modelle geladen sind. „leicht“ geht sofort.')
        : null);
  }

  function male(): void {
    if (gespeichert) {
      const g = gespeichert;
      ersetze(formular, h('div', { class: 'gespeichert', 'data-testid': 'gespeichert' },
        h('h2', {}, 'Angefangene Partie'),
        h('p', {}, `Runde ${g.runde} von ${g.runden}, ${g.spieler} Spieler, Stufe „${g.stufe}“.`)),
      gruppe('tempo', 'Tempo der Bots', TEMPI));
    } else {
      ersetze(formular,
        gruppe('spieler', 'Spieler am Tisch (du und die Bots)', SPIELERZAHLEN),
        gruppe('stufe', 'Stufe der Bots', STUFEN),
        gruppe('tempo', 'Tempo der Bots', TEMPI));
    }
    maleFuss();
  }

  ersetze(ziel, h('section', { class: 'tafel start' },
    h('h1', {}, 'Neurozard'),
    h('p', {}, 'Ein Stichspiel mit Ansagen und Sonderkarten gegen Computergegner, direkt im Browser und ohne Anmeldung.'),
    fortsetzen.hinweis ? h('p', { class: 'hinweis', role: 'status', 'data-testid': 'spielstand-hinweis' }, fortsetzen.hinweis) : null,
    formular, modelle, fuss,
    h('p', { class: 'verweis' }, h('a', { href: '/auswertung/' }, 'Auswertung: Wie die KI gelernt hat'))));
  male();
  maleModelle();
  void bereit.then((r) => {
    engineStand = r;
    maleFuss();
  });

  let letzter = engine.modelle.stand;
  return engine.beobachte(() => {
    maleModelle();
    if (engine.modelle.stand !== letzter) {
      letzter = engine.modelle.stand;
      maleFuss();
    }
  });
}
