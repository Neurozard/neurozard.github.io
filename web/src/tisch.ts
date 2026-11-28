// Ablauf einer Partie: Zustand holen, den Menschen wählen oder den Bot ziehen lassen, Ereignisse nacheinander zeigen.
// Welche Züge möglich sind, kommt ausschließlich aus api_legal.
import { ersetze, h } from './dom';
import type { Engine } from './engine';
import { FARBEN, karte, kartenKnopf, kartenObjekt, kartenText, kurzregel, ruecken, trenne, trumpfFlaeche, trumpfText, trumpfZeichen } from './karten';
import type { Aktion, Antwort, Ereignis, Export, Karte, Legal, Rundenende, Stand, Zug, Zustand } from './protokoll';
import * as spielstand from './spielstand';

const TITEL: Record<string, string> = {
  trumpf: 'Trumpffarbe wählen',
  werwolf: 'Werwolf: Trumpf bestimmen',
  weitergabe: 'Jongleur: Gib eine Karte nach links weiter',
  wolke: 'Wolke: Ändere deine Ansage',
};

interface Auswahl {
  titel: string;
  aktionen: Aktion[];
  abbrechbar: boolean;
}

export interface Optionen {
  spieler: number;
  stufe: spielstand.Gespeichert['stufe'];
  seed: string;
  dauer: number;
  verlassen: () => void;
  // Fortsetzen: gespeicherter Stand statt neuer Partie; passt er nicht zur Engine, wird er verworfen und `standKaputt` gerufen.
  stand?: Stand;
  standKaputt?: () => void;
  // Letzte Runde, deren Tafel laut Spielstand bestätigt ist.
  bestaetigt?: number;
}

// Fehler beim Import, die am Spielstand liegen (nicht an fehlenden Modellen oder der Engine).
const STAND_FEHLER = ['spielstand', 'format', 'regeln', 'illegale_aktion', 'konfiguration', 'stufe'];

class Abbruch extends Error {}

export class Tisch {
  private z!: Zustand;
  private legal: Legal | null = null;
  private meldung = '';
  private notiz = '';
  private handWahl: number | null = null;
  private ansageWahl: number | null = null;
  private dialog: Auswahl | null = null;
  private dialogWahl: number | null = null;
  // Gesetzt, solange ein entschiedener Stich liegen bleibt; dann ist niemand am Zug.
  private stichEnde: { gewinner: number; bombe: boolean } | null = null;
  private bestaetigt = 0;
  private gesichert: spielstand.Gespeichert | null = null;
  private tafel: { art: 'runde'; e: Rundenende; letzte: boolean } | { art: 'ende' } | null = null;
  private antworte: ((aktion: number) => void) | null = null;
  private weiter: (() => void) | null = null;
  private frei = 0;
  private beendet = false;
  private abbrecher = new Set<() => void>();

  private teile = {
    lage: h('section', { class: 'lage' }),
    spieler: h('section', { class: 'spieler' }),
    stich: h('section', { class: 'stich', 'aria-label': 'Aktueller Stich' }),
    meldung: h('p', { class: 'meldung', role: 'status', 'data-testid': 'meldung' }),
    handeln: h('section', { class: 'handeln' }),
    hand: h('section', { class: 'hand', 'aria-label': 'Deine Hand' }),
  };

  constructor(private ziel: HTMLElement, private engine: Engine, private opt: Optionen) {}

  async spiele(): Promise<void> {
    ersetze(this.ziel, h('p', { class: 'tafel' }, 'Karten werden gemischt …'));
    try {
      let offen: Rundenende | null = null;
      if (this.opt.stand) {
        const r = await this.engine.sende({ typ: 'import', stand: this.opt.stand });
        if (this.beendet) return;
        if (!r.ok && STAND_FEHLER.includes(r.fehler?.code ?? '')) {
          spielstand.loesche();
          this.opt.standKaputt?.();
          return;
        }
        if (!r.ok) throw new Error(r.fehler?.text);
        offen = await this.offeneTafel();
      } else {
        await this.rufe({ typ: 'newGame', config: { spieler: this.opt.spieler, stufen: this.opt.stufe, seed: this.opt.seed } });
      }
      await this.sichere();
      await this.hole();
      // Nach dem Spielende kennt `state` weder Trumpf noch Hand.
      if (!this.z.spielende) this.meldung = `${this.opt.stand ? 'Partie fortgesetzt. ' : ''}${this.rundenText(this.z.runde)}`;
      if (offen) await this.rundentafel(offen);
      this.frei = Date.now() + this.opt.dauer;
      if (!this.z.spielende) this.baue();
      await this.ablauf();
    } catch (e) {
      if (e instanceof Abbruch || this.beendet) return;
      ersetze(this.ziel, h('section', { class: 'tafel' },
        h('p', { class: 'fehler', role: 'alert' }, `Die Partie kann nicht fortgesetzt werden: ${(e as Error).message}`),
        h('button', { type: 'button', class: 'haupt', onclick: this.opt.verlassen }, 'Zurück zum Start')));
    }
  }

  beende(): void {
    this.beendet = true;
    for (const f of this.abbrecher) f();
  }

  private async rufe<T extends Antwort>(nachricht: object): Promise<T> {
    const r = await this.engine.sende<T>(nachricht);
    if (this.beendet) throw new Abbruch();
    if (!r.ok) throw new Error(r.fehler?.text);
    return r;
  }

  // Nach dem Import: die Tafel der letzten Runde, falls sie noch nicht bestätigt war. Spielstände ohne Merker gelten als bestätigt.
  private async offeneTafel(): Promise<Rundenende | null> {
    const { ereignisse } = await this.rufe<Zug>({ typ: 'events', n: 0 });
    const letzte = ereignisse.filter((e): e is Rundenende => e.typ === 'rundenende').at(-1);
    this.bestaetigt = this.opt.bestaetigt ?? letzte?.runde ?? 0;
    return letzte && letzte.runde > this.bestaetigt ? letzte : null;
  }

  // Nach jeder Aktion: Stand für das Neuladen merken, nach dem Spielende und der letzten Tafel löschen.
  private async sichere(): Promise<void> {
    const r = await this.engine.sende<Export>({ typ: 'export' });
    if (this.beendet || !r.ok) return;
    this.gesichert = { stand: r.stand, runde: r.runde, runden: r.runden, spieler: r.spieler, stufe: this.opt.stufe };
    this.merke(r.spielende);
  }

  private merke(spielende: boolean): void {
    const g = this.gesichert;
    if (!g) return;
    if (spielende && this.bestaetigt >= g.runden) spielstand.loesche();
    else spielstand.speichere({ ...g, bestaetigt: this.bestaetigt });
  }

  private async hole(): Promise<void> {
    this.z = await this.rufe<Zustand>({ typ: 'state' });
  }

  private async ablauf(): Promise<void> {
    for (;;) {
      if (this.z.spielende) {
        this.tafel = { art: 'ende' };
        this.male();
        return;
      }
      if (this.z.menschAmZug) {
        await this.halte();
        this.raeumeStich();
        this.legal = await this.rufe<Legal>({ typ: 'legal' });
        const aktion = await this.frage(this.legal);
        this.notiz = '';
        const zug = await this.rufe<Zug>({ typ: 'apply', aktion });
        await this.sichere();
        await this.zeige(zug, true);
      } else {
        this.male();
        // Die Suche darf so lange rechnen, wie die Anzeige ohnehin noch steht; die Engine begrenzt den Wert.
        const zeitMs = Math.max(0, Math.round(this.frei - Date.now()));
        const zug = await this.rufe<Zug>({ typ: 'botStep', zeitMs });
        await this.sichere();
        await this.zeige(zug, false);
      }
    }
  }

  private frage(legal: Legal): Promise<number> {
    this.handWahl = this.ansageWahl = this.dialogWahl = null;
    // Alles, was weder Ansage noch Ausspielen ist, geht in den allgemeinen Dialog.
    const sonst = legal.aktionen.filter((a) => a.typ !== 'karte' && a.typ !== 'ansage');
    this.dialog = sonst.length ? { titel: TITEL[sonst[0].typ] ?? 'Deine Entscheidung', aktionen: sonst, abbrechbar: false } : null;
    return new Promise((fertig, fehler) => {
      const ende = () => fehler(new Abbruch());
      this.abbrecher.add(ende);
      this.antworte = (id) => {
        this.antworte = this.legal = this.dialog = null;
        this.handWahl = this.ansageWahl = this.dialogWahl = null;
        this.abbrecher.delete(ende);
        this.male();   // die Auswahl verschwindet sofort, auch wenn die Engine noch rechnet
        fertig(id);
      };
      this.male();
    });
  }

  // Wartet, bis das zuletzt Gezeigte lange genug stand; „Weiter“ kürzt ab, offene Info-Seiten halten an.
  private async halte(): Promise<void> {
    while (!this.beendet && (Date.now() < this.frei || document.querySelector('dialog[open]'))) {
      await new Promise<void>((fertig) => {
        const ende = () => {
          clearTimeout(uhr);
          this.weiter = null;
          this.abbrecher.delete(ende);
          fertig();
        };
        const uhr = setTimeout(ende, Math.max(100, Math.min(250, this.frei - Date.now())));
        this.weiter = ende;
        this.abbrecher.add(ende);
      });
    }
    if (this.beendet) throw new Abbruch();
  }

  private raeumeStich(): void {
    if (!this.stichEnde) return;
    this.stichEnde = null;
    this.z.stich = { ...this.z.stich, farbe: null, karten: [] };
  }

  private name(sitz: number): string {
    return sitz === this.z.mensch ? 'Du' : `Bot ${sitz}`;
  }

  private tut(sitz: number, du: string, er: string): string {
    return sitz === this.z.mensch ? `Du ${du}` : `${this.name(sitz)} ${er}`;
  }

  private rundenText(runde: number): string {
    return `Runde ${runde} von ${this.z.runden}. Trumpf: ${trumpfText(this.z.trumpf)}.`;
  }

  private async zeige(zug: Zug, eigener: boolean): Promise<void> {
    // Nach einem Rundenwechsel gehört der neue Zustand erst nach der Rundentafel auf den Tisch.
    const rundeVorbei = zug.ereignisse.some((e) => e.typ === 'rundenende');
    const danach = rundeVorbei ? null : await this.rufe<Zustand>({ typ: 'state' });
    for (const e of zug.ereignisse) {
      if (e.typ === 'rundenende') {
        await this.halte();
        await this.rundentafel(e);
        continue;
      }
      if (e.typ === 'spielende') break;
      await this.halte();
      const dauer = await this.wende(e, danach, eigener);
      this.frei = Date.now() + dauer;
      this.male();
    }
    if (danach) {
      // Der Stich bleibt sichtbar, bis seine Anzeigezeit um ist.
      const offen = this.stichEnde ? this.z.stich : null;
      this.z = offen ? { ...danach, stich: offen } : danach;
      if (offen) {
        await this.halte();
        this.stichEnde = null;
        this.z = danach;
      }
    } else {
      await this.hole();
    }
  }

  // Überträgt ein Ereignis auf die Anzeige und liefert, wie lange es stehen soll.
  private async wende(e: Exclude<Ereignis, Rundenende | { typ: 'spielende' }>, danach: Zustand | null, eigener: boolean): Promise<number> {
    const d = this.opt.dauer;
    const ich = this.z.mensch;
    switch (e.typ) {
      case 'rundenstart':
        await this.hole();
        this.stichEnde = null;
        this.meldung = this.rundenText(e.runde);
        return d;
      case 'trumpf':
        this.z.trumpf = e.trumpf;
        this.meldung = `${this.tut(e.spieler, 'wählst', 'wählt')}: ${trumpfText(e.trumpf)}.`;
        return d;
      case 'werwolf':
        this.z.trumpf = e.trumpf;
        this.meldung = `${this.tut(e.spieler, 'bestimmst', 'bestimmt')} den Trumpf: ${trumpfText(e.trumpf)}.`;
        return d * 1.5;
      case 'ansage':
        this.z.ansagen[e.spieler] = e.wert;
        this.meldung = `${this.tut(e.spieler, 'sagst', 'sagt')} ${e.wert} an.`;
        return e.spieler === ich ? d / 3 : d;
      case 'karte':
        this.raeumeStich();
        this.z.stich.karten.push({ spieler: e.spieler, karte: e.karte });
        if (e.spieler === ich) this.z.hand = this.z.hand.filter((k) => k.id !== e.karte.id);
        this.meldung = `${this.tut(e.spieler, 'legst', 'legt')}: ${kartenText(e.karte)}.`;
        return eigener && e.spieler === ich ? d / 3 : d;
      case 'stich':
        this.z.stich = { ...this.z.stich, karten: e.karten };
        this.z.letzterStich = e;
        this.stichEnde = e;
        // Aus dem Ereignis gezählt: Nach dem letzten Stich der Runde gibt es keinen Zustand mehr, der ihn enthält.
        if (!e.bombe) this.z.stiche[e.gewinner]++;
        // `danach` fehlt, wenn mit diesem Stich die Runde endet; dann eröffnet niemand den nächsten.
        this.meldung = e.bombe
          ? `Bombe: Der Stich zählt für niemanden.${danach ? ` ${this.tut(e.gewinner, 'eröffnest', 'eröffnet')} den nächsten.` : ''}`
          : `${this.tut(e.gewinner, 'gewinnst', 'gewinnt')} den Stich.`;
        return d * 2;
      case 'weitergabe':
        this.meldung = `${this.tut(e.spieler, 'hast', 'hat')} eine Karte zum Weitergeben gewählt.`;
        return d / 2;
      case 'tausch':
        this.notiz = `Weitergabe: Du gibst ${kartenText(e.gegeben)} und erhältst ${kartenText(e.erhalten)}.`;
        this.meldung = this.notiz;
        if (danach) this.z.hand = danach.hand;
        return d * 2;
      case 'wolke':
        this.z.ansagen[e.spieler] = e.ansage;
        this.meldung = `Wolke: ${this.tut(e.spieler, 'änderst deine', 'ändert die')} Ansage auf ${e.ansage}.`;
        return d * 1.5;
    }
  }

  private async rundentafel(e: Rundenende): Promise<void> {
    this.z.punkte = e.gesamt;
    this.notiz = '';
    await new Promise<void>((fertig, fehler) => {
      const abbruch = () => fehler(new Abbruch());
      this.abbrecher.add(abbruch);
      this.tafel = { art: 'runde', e, letzte: e.runde === this.z.runden };
      this.weiter = () => {
        this.abbrecher.delete(abbruch);
        this.weiter = null;
        this.tafel = null;
        this.bestaetigt = e.runde;
        this.merke(e.runde === this.z.runden);
        fertig();
      };
      this.male();
    });
    this.stichEnde = null;
    this.frei = 0;
    // Nach dem Neuladen auf der letzten Tafel gibt es keinen Tisch mehr, nur noch den Endstand.
    if (!this.z.spielende) this.baue();
  }

  // --- Darstellung ---------------------------------------------------------------------------------------------

  private baue(): void {
    const t = this.teile;
    ersetze(this.ziel, h('div', { class: 'tisch' },
      h('div', { class: 'oben' }, t.lage, t.spieler),
      h('div', { class: 'mitte' }, t.stich, t.meldung, t.handeln),
      t.hand));
    this.male();
  }

  private male(): void {
    if (this.tafel) {
      this.maleTafel();
      return;
    }
    if (!this.teile.lage.isConnected) return;
    this.maleLage();
    this.maleSpieler();
    this.maleStich();
    this.teile.meldung.textContent = this.meldung;
    this.maleHandeln();
    this.maleHand();
    this.teile.hand.parentElement!.classList.toggle('kartenwahl', Boolean(this.dialog && waehltKarten(this.dialog)));
  }

  private maleTafel(): void {
    const t = this.tafel!;
    const sitze = [...Array(this.z.spieler).keys()];
    // Absteigend nach Punkten; die Sortierung ist stabil, bei Gleichstand bleibt die Sitzfolge.
    const nachPunkten = (werte: number[]) => [...sitze].sort((a, b) => werte[b] - werte[a]);
    if (t.art === 'runde') {
      const { e } = t;
      ersetze(this.ziel, h('section', { class: 'tafel', 'data-testid': 'rundenende' },
        h('h2', {}, `Runde ${e.runde} von ${this.z.runden} beendet`),
        h('table', {},
          h('thead', {}, h('tr', {}, ...['Spieler', 'Ansage', 'Stiche', 'Runde', 'Gesamt'].map((s) => h('th', { scope: 'col' }, s)))),
          h('tbody', {}, ...nachPunkten(e.gesamt).map((p) => h('tr', { class: p === this.z.mensch ? 'ich' : '' },
            h('th', { scope: 'row' }, `${platz(e.gesamt, p)}. ${this.name(p)}`),
            h('td', {}, String(e.ansagen[p])),
            h('td', {}, String(e.stiche[p])),
            h('td', {}, punkte(e.punkte[p], true)),
            h('td', {}, punkte(e.gesamt[p])))))),
        h('button', { type: 'button', class: 'haupt', 'data-testid': 'naechste', onclick: () => this.weiter?.() },
          t.letzte ? 'Zum Endstand' : 'Nächste Runde')));
      return;
    }
    const sieger = this.z.sieger ?? [];
    const reihe = nachPunkten(this.z.punkte);
    const titel = !sieger.includes(this.z.mensch)
      ? `${sieger.map((p) => this.name(p)).join(' und ')} ${sieger.length > 1 ? 'gewinnen' : 'gewinnt'}`
      : sieger.length > 1 ? 'Gleichstand an der Spitze, du bist dabei' : 'Du hast gewonnen';
    ersetze(this.ziel, h('section', { class: 'tafel', 'data-testid': 'spielende' },
      h('h2', {}, titel),
      h('table', {},
        h('thead', {}, h('tr', {}, ...['Spieler', 'Punkte', ''].map((s) => h('th', { scope: 'col' }, s)))),
        h('tbody', {}, ...reihe.map((p) => h('tr', { class: p === this.z.mensch ? 'ich' : '' },
          h('th', { scope: 'row' }, this.name(p)),
          h('td', {}, punkte(this.z.punkte[p])),
          h('td', {}, sieger.includes(p) ? 'Sieg' : ''))))),
      h('button', { type: 'button', class: 'haupt', 'data-testid': 'neu', onclick: this.opt.verlassen }, 'Neues Spiel')));
  }

  private maleLage(): void {
    const z = this.z;
    const genommen = z.werwolf !== null;
    const alte = z.trumpfkarte ? karte(z.trumpfkarte) : null;
    if (genommen) alte?.classList.add('genommen');
    ersetze(this.teile.lage,
      h('div', {},
        h('strong', { 'data-testid': 'runde' }, `Runde ${z.runde} von ${z.runden}`),
        h('div', {}, 'Trumpf: ', trumpfZeichen(z.trumpf)),
        z.trumpfkarte
          ? h('div', { class: 'klein' }, 'Aufgedeckt: ', genommen ? h('s', {}, z.trumpfkarte.name) : z.trumpfkarte.name)
          : null),
      h('div', { class: 'stapel' }, ruecken(), alte),
      // Bis zum ersten Stich; solange der Mensch noch den Trumpf bestimmt, erklärt es der Dialog.
      genommen && !z.letzterStich && !(z.werwolf === z.mensch && z.trumpf === null) ? this.werwolfText() : null);
  }

  private werwolfText(): HTMLElement | null {
    const { werwolf, trumpfkarte, trumpf, mensch } = this.z;
    if (werwolf === null || !trumpfkarte) return null;
    const neu = kartenObjekt(trumpfkarte);
    const text = werwolf === mensch && trumpf === null
      ? `Du hattest den Werwolf und hast dafür ${neu} bekommen, auf deiner Hand mit „neu“ markiert. Bestimme jetzt den Trumpf.`
      : `${this.tut(werwolf, 'hast', 'hat')} mit dem Werwolf ${neu} genommen. ${
        trumpf === null ? 'Der Trumpf wird gewählt.' : `Trumpf jetzt: ${trumpfText(trumpf)}.`}`;
    return h('p', { class: 'werwolf', 'data-testid': 'werwolf' }, text);
  }

  private maleSpieler(): void {
    const z = this.z;
    const dran = this.stichEnde ? -1 : z.amZug;
    ersetze(this.teile.spieler, h('table', {},
      h('thead', {}, h('tr', {}, ...['Spieler', 'Ansage', 'Stiche', 'Punkte'].map((s) => h('th', { scope: 'col' }, s)))),
      h('tbody', {}, ...[...Array(z.spieler).keys()].map((p) => h('tr', {
        class: `${p === z.mensch ? 'ich' : ''}${p === dran ? ' dran' : ''}`,
        'aria-current': p === dran ? 'true' : undefined,
      },
      h('th', { scope: 'row' },
        h('span', { class: 'pfeil', 'aria-hidden': 'true' }, p === dran ? '→' : ''),
        `${platz(z.punkte, p)}. ${this.name(p)}`,
        p === z.geber ? h('span', { class: 'marke' }, 'Geber') : null),
      h('td', {}, z.ansagen[p] === null ? '–' : String(z.ansagen[p])),
      h('td', {}, String(z.stiche[p])),
      h('td', {}, punkte(z.punkte[p])))))));
  }

  private maleStich(): void {
    const karten = this.z.stich.karten;
    ersetze(this.teile.stich, ...(karten.length
      ? karten.map((g) => {
        // Ein Bombenstich hat keinen Gewinner.
        const gewinnt = this.stichEnde && !this.stichEnde.bombe && g.spieler === this.stichEnde.gewinner;
        return h('figure', { class: gewinnt ? 'gewinnt' : '' },
          karte(g.karte),
          h('figcaption', {}, this.name(g.spieler),
            gewinnt ? ' ' : null,
            gewinnt ? h('span', {}, g.spieler === this.z.mensch ? 'gewinnst' : 'gewinnt') : null));
      })
      : [h('p', { class: 'leer' }, 'Noch keine Karte im Stich')]));
  }

  private maleHandeln(): void {
    const teile: (HTMLElement | null)[] = [this.notiz && this.notiz !== this.meldung ? h('p', { class: 'notiz' }, this.notiz) : null];
    if (!this.antworte || !this.legal) {
      teile.push(h('p', {}, this.z.menschAmZug || this.stichEnde ? '' : `${this.name(this.z.amZug)} ist am Zug`),
        h('button', {
          type: 'button', 'data-testid': 'weiter', 'data-fokus': 'weiter',
          onclick: () => {
            this.frei = 0;
            this.weiter?.();
          },
        }, 'Weiter'));
    } else if (this.dialog) {
      teile.push(this.maleDialog(this.dialog));
    } else if (this.legal.aktionen.some((a) => a.typ === 'ansage')) {
      teile.push(this.maleAnsage(this.legal));
    } else {
      const gewaehlt = this.z.hand.find((k) => k.id === this.handWahl);
      const gesperrt = this.z.hand.some((k) => !this.aktionenZu(k.name).length);
      const farbe = this.z.stich.farbe;
      teile.push(gesperrt && farbe ? h('p', { class: 'grund', 'data-testid': 'grund' }, `Du musst ${FARBEN[farbe].name} bedienen.`) : null,
      gewaehlt ? beschreibung(gewaehlt) : h('p', {}, 'Du bist am Zug. Wähle eine Karte.'),
      h('button', {
        type: 'button', class: 'haupt', 'data-testid': 'spielen', 'data-fokus': 'spielen',
        disabled: !gewaehlt, onclick: () => this.spieleKarte(),
      }, 'Karte spielen'));
    }
    ersetze(this.teile.handeln, ...teile);
  }

  private maleAnsage(legal: Legal): HTMLElement {
    const zahlen = [
      ...legal.aktionen.map((a) => ({ wert: a.wert!, aktion: a as Aktion | null })),
      ...legal.gesperrt.map((g) => ({ wert: g.wert, aktion: null })),
    ].sort((a, b) => a.wert - b.wert);
    const gewaehlt = legal.aktionen.find((a) => a.id === this.ansageWahl);
    return h('div', { class: 'dialog', role: 'group', 'aria-label': 'Ansage', 'data-testid': 'ansage' },
      h('h2', {}, 'Wie viele Stiche machst du?'),
      h('div', { class: 'zahlen' }, ...zahlen.map(({ wert, aktion }) => h('button', {
        type: 'button',
        class: aktion ? (aktion.id === this.ansageWahl ? 'gewaehlt' : '') : 'gesperrt',
        'aria-pressed': aktion ? String(aktion.id === this.ansageWahl) : undefined,
        'aria-label': aktion ? aktion.text : `${wert} ist gesperrt`,
        'data-fokus': `ansage-${wert}`,
        disabled: !aktion,
        onclick: () => {
          if (this.ansageWahl === aktion!.id) this.antworte?.(aktion!.id);
          else {
            this.ansageWahl = aktion!.id;
            this.male();
          }
        },
      }, String(wert)))),
      ...legal.gesperrt.map((g) => h('p', { class: 'hinweis', 'data-testid': 'gesperrt' }, `${g.wert} ist gesperrt. ${g.grund}`)),
      h('button', {
        type: 'button', class: 'haupt', 'data-testid': 'ansagen', 'data-fokus': 'ansagen',
        disabled: !gewaehlt, onclick: () => this.antworte?.(gewaehlt!.id),
      }, gewaehlt ? gewaehlt.text : 'Zahl wählen'));
  }

  private maleDialog(d: Auswahl): HTMLElement {
    // Mehrere verschiedene Karten zur Wahl: erst markieren, dann bestätigen (gegen Fehlgriffe).
    const zweistufig = waehltKarten(d);
    const gewaehlt = d.aktionen.find((a) => a.id === this.dialogWahl);
    // Beschrieben wird die markierte Karte oder die eine Karte, um deren Spielweise es geht.
    const beschrieben = zweistufig ? gewaehlt?.karte : d.aktionen[0].karte;
    return h('div', { class: 'dialog', role: 'group', 'aria-label': d.titel, 'data-testid': 'dialog' },
      h('h2', {}, d.titel),
      d.aktionen[0].typ === 'werwolf' ? this.werwolfText() : null,
      h('div', { class: `optionen${zweistufig ? ' karten' : ''}` }, ...d.aktionen.map((a) => h('button', {
        type: 'button',
        class: `${a.karte ? 'mit-karte' : ''}${a.id === this.dialogWahl ? ' gewaehlt' : ''}`,
        'aria-pressed': zweistufig ? String(a.id === this.dialogWahl) : undefined,
        'aria-label': zweistufig ? a.text : undefined,
        'data-testid': 'option',
        'data-fokus': `option-${a.id}`,
        onclick: () => {
          if (!zweistufig || this.dialogWahl === a.id) this.antworte?.(a.id);
          else {
            this.dialogWahl = a.id;
            this.male();
          }
        },
      },
      a.karte ? karte(a.karte) : a.trumpf && a.trumpf !== 'kein' ? trumpfFlaeche(a.trumpf) : null,
      zweistufig ? null : h('span', {}, trenne(a.text))))),
      beschrieben && kurzregel(beschrieben) ? beschreibung(beschrieben) : null,
      zweistufig ? h('button', {
        type: 'button', class: 'haupt', 'data-testid': 'bestaetigen', 'data-fokus': 'bestaetigen',
        disabled: !gewaehlt, onclick: () => this.antworte?.(gewaehlt!.id),
      }, gewaehlt ? gewaehlt.text : 'Karte wählen') : null,
      d.abbrechbar ? h('button', {
        type: 'button', 'data-fokus': 'abbrechen',
        onclick: () => {
          this.dialog = null;
          this.male();
        },
      }, 'Andere Karte wählen') : null);
  }

  // Gleichwertige Karten (Zauberer, Narren) tragen denselben Namen; die Engine nennt nur eine davon.
  private aktionenZu(name: string): Aktion[] {
    return this.legal?.aktionen.filter((a) => a.typ === 'karte' && a.karte?.name === name) ?? [];
  }

  private spieleKarte(): void {
    const k = this.z.hand.find((c) => c.id === this.handWahl);
    if (!k) return;
    const aktionen = this.aktionenZu(k.name);
    if (aktionen.length === 1) this.antworte?.(aktionen[0].id);
    else if (aktionen.length > 1) {
      this.dialog = { titel: `${k.name}: Wie spielst du die Karte?`, aktionen, abbrechbar: true };
      this.dialogWahl = null;
      this.male();
    }
  }

  private maleHand(): void {
    const spielt = Boolean(this.antworte && this.legal?.aktionen.some((a) => a.typ === 'karte'));
    ersetze(this.teile.hand, ...this.z.hand.map((k) => {
      const moeglich = spielt && this.aktionenZu(k.name).length > 0;
      const knopf = kartenKnopf(k, {
        fokus: `hand-${k.id}`,
        gewaehlt: k.id === this.handWahl,
        disabled: spielt && !moeglich,
        onclick: () => {
          if (!moeglich) return;
          if (this.handWahl === k.id) this.spieleKarte();
          else {
            this.handWahl = k.id;
            this.dialog = null;
            this.male();
          }
        },
      });
      if (spielt && !moeglich) knopf.classList.add('gedimmt');
      if (!spielt) knopf.setAttribute('aria-disabled', 'true');
      // Die Karte, die der eigene Werwolf eingetauscht hat.
      if (this.z.werwolf === this.z.mensch && k.id === this.z.trumpfkarte?.id) {
        knopf.classList.add('neu');
        knopf.setAttribute('aria-label', `${kartenText(k)}, neu durch den Werwolf`);
        knopf.append(h('span', { class: 'neu-wort' }, 'neu'));
      }
      return knopf;
    }));
  }
}

function beschreibung(k: Karte): HTMLElement {
  const regel = kurzregel(k);
  return h('div', { class: 'beschreibung', 'data-testid': 'beschreibung' },
    h('strong', {}, k.name),
    regel ? h('p', {}, regel) : null);
}

function waehltKarten(d: Auswahl): boolean {
  return new Set(d.aktionen.map((a) => a.karte?.id)).size > 1;
}

// Gleiche Punkte teilen sich den Platz.
function platz(werte: number[], sitz: number): number {
  return 1 + werte.filter((w) => w > werte[sitz]).length;
}

function punkte(n: number, vorzeichen = false): string {
  const s = String(Math.abs(n));
  return n < 0 ? `−${s}` : vorzeichen && n > 0 ? `+${s}` : s;
}
