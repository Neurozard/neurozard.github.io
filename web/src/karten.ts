// Die Regeltexte sind reine Anzeige; was spielbar ist, sagt allein die Engine.
import { h } from './dom';
import type { Farbe, Karte, Trumpf } from './protokoll';

export const FARBEN: Record<Farbe, { name: string; zeichen: string }> = {
  rot: { name: 'Rot', zeichen: 'α' },
  gelb: { name: 'Gelb', zeichen: 'β' },
  blau: { name: 'Blau', zeichen: 'γ' },
  gruen: { name: 'Grün', zeichen: 'δ' },
};

// Nur Zeichen, die in der ausgelieferten Schrift stehen (Prüfung in tests/dist.spec.mjs).
const SONDERKARTEN: Record<string, { zeichen: string; regel: string }> = {
  Drache: { zeichen: '↑', regel: 'Gewinnt den Stich' },
  Fee: { zeichen: '↓', regel: 'Schlägt den Drachen, sonst wie Narr' },
  Bombe: { zeichen: '∅', regel: 'Stich zählt für niemanden' },
  Werwolf: { zeichen: '⇨', regel: 'Tauscht gegen die Trumpfkarte' },
  Jongleur: { zeichen: '∞', regel: 'Wert 7½, dann Karten weitergeben' },
  Wolke: { zeichen: '±', regel: 'Wert 9¾, Ansage ±1' },
  Gestaltwandler: { zeichen: '≈', regel: 'Zauberer oder Narr' },
};

// Weiche Trennstellen für schmale Karten.
const TRENNUNG: Record<string, string> = {
  Gestaltwandler: 'Ge\u00adstalt\u00adwand\u00adler',
  Jongleur: 'Jon\u00adgleur',
  Werwolf: 'Wer\u00adwolf',
  Zauberer: 'Zau\u00adberer',
};

export function trenne(text: string): string {
  return text.replace(/Gestaltwandler/g, TRENNUNG.Gestaltwandler);
}

function zahl(k: Karte): { farbe: Farbe; wert: string } | null {
  const m = /^(\S+) (\d+)$/.exec(k.name);
  const farbe = m && (Object.keys(FARBEN) as Farbe[]).find((f) => FARBEN[f].name === m[1]);
  return farbe ? { farbe, wert: m[2] } : null;
}

function zusatz(k: Karte): string {
  if (k.farbe) return `gespielt als ${FARBEN[k.farbe].name}`;
  if (k.als) return `gespielt als ${k.als === 'narr' ? 'Narr' : 'Zauberer'}`;
  return '';
}

// „hat … genommen“: Sonderkarten brauchen einen Artikel.
const GENOMMEN: Record<string, string> = {
  Zauberer: 'einen Zauberer',
  Narr: 'einen Narren',
  Drache: 'den Drachen',
  Fee: 'die Fee',
  Bombe: 'die Bombe',
  Jongleur: 'den Jongleur',
  Wolke: 'die Wolke',
  Gestaltwandler: 'den Gestaltwandler',
};

export function kartenObjekt(k: Karte): string {
  return GENOMMEN[k.name] ?? k.name;
}

export function kartenText(k: Karte): string {
  return zusatz(k) ? `${k.name}, ${zusatz(k)}` : k.name;
}

export function kurzregel(k: Karte): string {
  return SONDERKARTEN[k.name]?.regel ?? '';
}

function inhalt(k: Karte): { klasse: string; teile: HTMLElement[] } {
  const z = zahl(k);
  if (z) {
    const f = FARBEN[z.farbe];
    return {
      klasse: `zahl farbe-${z.farbe}`,
      teile: [
        h('span', { class: 'ecke' }, h('b', {}, z.wert), h('span', {}, f.zeichen)),
        h('span', { class: 'fuss' }, f.name),
      ],
    };
  }
  if (k.name === 'Zauberer' || k.name === 'Narr') {
    return {
      klasse: 'weiss gross',
      teile: [h('b', {}, k.name === 'Narr' ? 'N' : 'W'), ...(k.als ? [] : [h('span', { class: 'fuss' }, TRENNUNG[k.name] ?? k.name)])],
    };
  }
  const teile = [
    h('span', { class: 'zeichen' }, SONDERKARTEN[k.name]?.zeichen ?? ''),
    h('b', { class: 'titel' }, TRENNUNG[k.name] ?? k.name),
  ];
  if (k.farbe) {
    const f = FARBEN[k.farbe];
    teile.push(h('span', { class: `band farbe-${k.farbe}` }, `${f.zeichen} ${f.name}`));
  } else if (k.als) {
    teile.push(h('span', { class: 'band' }, `als ${k.als === 'narr' ? 'Narr' : 'Zauberer'}`));
  }
  return { klasse: 'weiss sonder', teile };
}

export function karte(k: Karte): HTMLElement {
  const { klasse, teile } = inhalt(k);
  return h('span', { class: `karte ${klasse}`, role: 'img', 'aria-label': kartenText(k) }, ...teile);
}

export function kartenKnopf(k: Karte, eig: { onclick: () => void; disabled?: boolean; gewaehlt?: boolean; fokus: string }): HTMLElement {
  const { klasse, teile } = inhalt(k);
  return h('button', {
    type: 'button',
    class: `karte ${klasse}${eig.gewaehlt ? ' gewaehlt' : ''}`,
    'aria-label': kartenText(k),
    'aria-pressed': eig.gewaehlt ? 'true' : 'false',
    'data-fokus': eig.fokus,
    'data-karte': k.name,
    disabled: eig.disabled,
    onclick: eig.onclick,
  }, ...teile);
}

export function ruecken(): HTMLElement {
  return h('span', { class: 'karte ruecken', 'aria-hidden': 'true' });
}

export function trumpfZeichen(t: Trumpf): HTMLElement {
  if (t === null) return h('span', { class: 'trumpf' }, 'wird gewählt');
  if (t === 'kein') return h('span', { class: 'trumpf' }, 'kein Trumpf');
  return h('span', { class: `trumpf farbe-${t}` }, `${FARBEN[t].zeichen} ${FARBEN[t].name}`);
}

// Nur die Farbfläche mit Zeichen, neben einem Text, der die Farbe nennt.
export function trumpfFlaeche(farbe: Farbe): HTMLElement {
  return h('span', { class: `trumpf farbe-${farbe}`, 'aria-hidden': 'true' }, FARBEN[farbe].zeichen);
}

export function trumpfText(t: Trumpf): string {
  if (t === null) return 'wird gewählt';
  return t === 'kein' ? 'kein Trumpf' : FARBEN[t].name;
}
