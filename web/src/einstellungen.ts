export const SPIELERZAHLEN = [3, 4, 5, 6] as const;
export const STUFEN = ['leicht', 'mittel', 'schwer'] as const;
export const TEMPI = ['langsam', 'normal', 'schnell'] as const;

export interface Einstellungen {
  spieler: (typeof SPIELERZAHLEN)[number];
  stufe: (typeof STUFEN)[number];
  tempo: (typeof TEMPI)[number];
}

// Jede Stufe tritt als Charakter auf, überall mit demselben Namen.
export const CHARAKTER: Record<(typeof STUFEN)[number], string> = { leicht: 'Lehrling', mittel: 'Taktiker', schwer: 'Neurozard' };
export const gegnerName = (stufe: (typeof STUFEN)[number]) => `${CHARAKTER[stufe]} (${stufe})`;

// Anzeigedauer eines Ereignisses in Millisekunden.
export const DAUER: Record<Einstellungen['tempo'], number> = { langsam: 1500, normal: 850, schnell: 350 };

const SCHLUESSEL = 'neurozard.einstellungen';

function wahl<T>(erlaubt: readonly T[], wert: unknown, sonst: T): T {
  return erlaubt.includes(wert as T) ? (wert as T) : sonst;
}

export function lade(): Einstellungen {
  let roh: Partial<Record<keyof Einstellungen, unknown>> = {};
  try {
    roh = JSON.parse(localStorage.getItem(SCHLUESSEL) ?? '{}') ?? {};
  } catch {
    // Speicher gesperrt oder Inhalt unlesbar: Standardwerte.
  }
  return {
    spieler: wahl(SPIELERZAHLEN, roh.spieler, 4),
    stufe: wahl(STUFEN, roh.stufe, 'leicht'),
    tempo: wahl(TEMPI, roh.tempo, 'normal'),
  };
}

export function speichere(e: Einstellungen): void {
  try {
    localStorage.setItem(SCHLUESSEL, JSON.stringify(e));
  } catch {
    // Ohne Speicher gelten die Einstellungen bis zum Neuladen.
  }
}
