// Antworten der Engine, Beschreibung in wasm/PROTOKOLL.md.

export interface Karte {
  id: number;
  code: string;
  name: string;
  farbe?: Farbe;
  als?: string;
}

export type Farbe = 'blau' | 'rot' | 'gruen' | 'gelb';
export type Trumpf = Farbe | 'kein' | null;

export interface Fehler {
  code: string;
  text: string;
}

export interface Antwort {
  ok: boolean;
  fehler?: Fehler;
}

export interface Gelegt {
  spieler: number;
  karte: Karte;
}

export interface Zustand extends Antwort {
  spieler: number;
  mensch: number;
  runde: number;
  runden: number;
  geber: number;
  phase: string;
  amZug: number;
  menschAmZug: boolean;
  spielende: boolean;
  punkte: number[];
  sieger?: number[];
  trumpfkarte: Karte | null;
  trumpf: Trumpf;
  werwolf: number | null;
  hand: Karte[];
  ansagen: (number | null)[];
  // Wolke-Änderung dieser Runde (höchstens eine), sonst null.
  wolke: Wolke | null;
  stiche: number[];
  stich: { eroeffner: number; farbe: Farbe | null; karten: Gelegt[] };
  letzterStich: { gewinner: number; bombe: boolean; karten: Gelegt[] } | null;
}

export interface Aktion {
  id: number;
  typ: string;
  text: string;
  karte?: Karte;
  wert?: number;
  trumpf?: Trumpf;
}

export interface Legal extends Antwort {
  aktionen: Aktion[];
  gesperrt: { typ: string; wert: number; grund: string }[];
}

export type Ereignis =
  | { typ: 'rundenstart'; runde: number; trumpfkarte: Karte | null; trumpf: Trumpf }
  | { typ: 'trumpf' | 'werwolf'; spieler: number; trumpf: Trumpf }
  | { typ: 'ansage'; spieler: number; wert: number }
  | { typ: 'karte'; spieler: number; karte: Karte }
  | { typ: 'stich'; gewinner: number; bombe: boolean; karten: Gelegt[] }
  | { typ: 'weitergabe'; spieler: number; karte: Karte | null }
  | { typ: 'tausch'; gegeben: Karte; erhalten: Karte }
  | { typ: 'wolke'; spieler: number; delta: number; von: number; ansage: number }
  | Rundenende
  | { typ: 'spielende'; gesamt: number[]; sieger: number[] };

export interface Wolke {
  spieler: number;
  von: number;
  auf: number;
}

export interface Rundenende {
  typ: 'rundenende';
  runde: number;
  ansagen: number[];
  stiche: number[];
  punkte: number[];
  gesamt: number[];
  wolke: Wolke | null;
}

export interface Zug extends Antwort {
  ereignisse: Ereignis[];
}

export interface Stand {
  format: number;
  preset: string;
  config: { spieler: number; mensch: number; stufen: string[] };
  seed: string;
  aktionen: number[];
}

export interface Export extends Antwort {
  stand: Stand;
  runde: number;
  runden: number;
  spieler: number;
  spielende: boolean;
}
