import { ersetze, h } from './dom';
import { SPIELERZAHLEN, STUFEN, TEMPI, speichere, type Einstellungen } from './einstellungen';
import type { Engine } from './engine';

const STUFEN_TEXT: Record<Einstellungen['stufe'], string> = {
  leicht: 'Die Bots spielen nach festen Faustregeln.',
  mittel: 'Die Bots entscheiden mit einem neuronalen Netz.',
  schwer: 'Netz und Vorausberechnung; je langsamer das Tempo, desto länger denken die Bots (0,5 bis 1,5 Sekunden).',
};

const MB = (bytes: number) => (bytes / 1e6).toLocaleString('de-DE', { minimumFractionDigits: 1, maximumFractionDigits: 1 });

export function zeigeStart(
  ziel: HTMLElement,
  engine: Engine,
  bereit: Promise<{ ok: boolean; text?: string }>,
  einstellungen: Einstellungen,
  starte: () => void,
): () => void {
  let engineStand: { ok: boolean; text?: string } | null = null;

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
    const braucht = einstellungen.stufe !== 'leicht';
    const wartet = braucht && engine.modelle.stand !== 'bereit';
    ersetze(fuss,
      engineStand && !engineStand.ok
        ? h('p', { class: 'fehler', role: 'alert' }, `Die Engine ließ sich nicht laden: ${engineStand.text}`)
        : null,
      h('button', {
        type: 'button', class: 'haupt', 'data-testid': 'starten', 'data-fokus': 'starten',
        disabled: !engineStand?.ok || wartet, onclick: starte,
      }, 'Spiel starten'),
      wartet && engine.modelle.stand === 'laedt'
        ? h('p', { class: 'hinweis' }, 'Diese Stufe startet, sobald die Modelle geladen sind. „leicht“ geht sofort.')
        : null);
  }

  function male(): void {
    ersetze(formular,
      gruppe('spieler', 'Spieler am Tisch (du und die Bots)', SPIELERZAHLEN),
      gruppe('stufe', 'Stufe der Bots', STUFEN),
      gruppe('tempo', 'Tempo der Bots', TEMPI));
    maleFuss();
  }

  ersetze(ziel, h('section', { class: 'tafel start' },
    h('h1', {}, 'Neurozard'),
    h('p', {}, 'Ein Stichspiel mit Ansagen und Sonderkarten gegen Computergegner, direkt im Browser und ohne Anmeldung.'),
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
