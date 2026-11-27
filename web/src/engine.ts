import { MANIFEST } from './manifest.gen';
import type { Antwort } from './protokoll';

// Kleinstes Modul mit einer SIMD-Anweisung; Browser ohne SIMD lehnen es ab.
const SIMD_PROBE = new Uint8Array([
  0, 97, 115, 109, 1, 0, 0, 0, 1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11,
]);

const pfad = (datei: string) => `${import.meta.env.BASE_URL}${datei}`;
const MODELL_BYTES = MANIFEST.policy.bytes + MANIFEST.wert.bytes;

export type Modellstand =
  | { stand: 'laedt'; geladen: number; gesamt: number }
  | { stand: 'bereit' }
  | { stand: 'fehler'; text: string };

interface Offen {
  fertig: (antwort: Antwort) => void;
  fortschritt?: (geladen: number) => void;
}

export class Engine {
  modelle: Modellstand = { stand: 'laedt', geladen: 0, gesamt: MODELL_BYTES };
  private dateien: object;
  private worker: Worker;
  private offen = new Map<number, Offen>();
  private naechste = 0;
  private kaputt: string | null = null;
  private beobachter = new Set<() => void>();

  constructor(ohneSimd: boolean) {
    const engine = MANIFEST[!ohneSimd && WebAssembly.validate(SIMD_PROBE) ? 'simd' : 'basis'];
    this.dateien = {
      engine: { js: pfad(engine.js), wasm: pfad(engine.wasm) },
      policy: { url: pfad(MANIFEST.policy.url), sha256: MANIFEST.policy.sha256 },
      wert: { url: pfad(MANIFEST.wert.url), sha256: MANIFEST.wert.sha256 },
    };
    // Der Worker und die Engine liegen unverändert in public/; Vite soll sie nicht bündeln.
    this.worker = new Worker(pfad(MANIFEST.worker), { type: 'module' });
    this.worker.onmessage = (e) => {
      const { id, antwort, fortschritt } = e.data;
      const o = this.offen.get(id);
      if (!o) return;
      if (fortschritt) {
        o.fortschritt?.(fortschritt.geladen);
        return;
      }
      this.offen.delete(id);
      o.fertig(antwort);
    };
    this.worker.onerror = (e) => {
      this.kaputt = e.message || 'Der Web Worker ließ sich nicht starten.';
      for (const o of this.offen.values()) o.fertig(this.absage());
      this.offen.clear();
    };
  }

  private absage(): Antwort {
    return { ok: false, fehler: { code: 'intern', text: this.kaputt ?? '' } };
  }

  sende<T extends Antwort = Antwort>(nachricht: object, fortschritt?: (geladen: number) => void): Promise<T> {
    if (this.kaputt !== null) return Promise.resolve(this.absage() as T);
    return new Promise((fertig) => {
      const id = this.naechste++;
      this.offen.set(id, { fertig: fertig as Offen['fertig'], fortschritt });
      this.worker.postMessage({ ...nachricht, dateien: this.dateien, id });
    });
  }

  beobachte(f: () => void): () => void {
    this.beobachter.add(f);
    return () => this.beobachter.delete(f);
  }

  private melde(m: Modellstand): void {
    this.modelle = m;
    for (const f of this.beobachter) f();
  }

  async ladeModelle(): Promise<void> {
    const gesamt = MODELL_BYTES;
    this.melde({ stand: 'laedt', geladen: 0, gesamt });
    const r = await this.sende({ typ: 'init', fortschritt: true }, (geladen) => this.melde({ stand: 'laedt', geladen, gesamt }));
    this.melde(r.ok ? { stand: 'bereit' } : { stand: 'fehler', text: r.fehler?.text ?? 'Unbekannter Fehler' });
  }
}
