// Spielstand der laufenden Partie im localStorage: der Stand aus `export` (wasm/PROTOKOLL.md) und für den Start Runde,
// Spielerzahl und Stufe. Ist der Speicher gesperrt oder voll, läuft das Spiel einfach ohne.
import { STUFEN, type Einstellungen } from './einstellungen';
import type { Stand } from './protokoll';

const SCHLUESSEL = 'neurozard.spielstand';

export const KAPUTT = 'Gespeicherte Partie konnte nicht geladen werden.';

export interface Gespeichert {
  stand: Stand;
  runde: number;
  runden: number;
  spieler: number;
  stufe: Einstellungen['stufe'];
  // Letzte Runde, deren Rundentafel bestätigt ist (0 = keine); fehlt in älteren Ständen.
  bestaetigt?: number;
}

export type Gelesen = { art: 'keiner' } | { art: 'da'; gespeichert: Gespeichert } | { art: 'kaputt' };

const ganz = (x: unknown, von: number, bis: number) => Number.isInteger(x) && (x as number) >= von && (x as number) <= bis;

// Nur der Aufbau; ob die Aktionen zur Partie passen, prüft die Engine beim Import.
function passt(g: Partial<Gespeichert> | null): g is Gespeichert {
  return typeof g === 'object' && g !== null
    && typeof g.stand === 'object' && g.stand !== null && g.stand.format === 1 && Array.isArray(g.stand.aktionen)
    && ganz(g.spieler, 3, 6) && ganz(g.runden, 1, 20) && ganz(g.runde, 1, g.runden as number)
    && STUFEN.includes(g.stufe as Einstellungen['stufe'])
    && (g.bestaetigt === undefined || ganz(g.bestaetigt, 0, g.runden as number));
}

export function lies(): Gelesen {
  let roh: string | null;
  try {
    roh = localStorage.getItem(SCHLUESSEL);
  } catch {
    return { art: 'keiner' };
  }
  if (roh === null) return { art: 'keiner' };
  try {
    const g = JSON.parse(roh);
    if (passt(g)) return { art: 'da', gespeichert: g };
  } catch {
    // unlesbar: wie ein unpassender Stand
  }
  loesche();
  return { art: 'kaputt' };
}

export function speichere(g: Gespeichert): void {
  try {
    localStorage.setItem(SCHLUESSEL, JSON.stringify(g));
  } catch {
    // Ohne Speicher geht die Partie beim Neuladen verloren, sonst ändert sich nichts.
  }
}

export function loesche(): void {
  try {
    localStorage.removeItem(SCHLUESSEL);
  } catch {
    // gesperrt: es gibt ohnehin nichts zu löschen
  }
}
