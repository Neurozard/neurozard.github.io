// Ablauf einer Partie: Zustand holen, den Menschen wählen oder den Bot ziehen lassen, Ereignisse nacheinander zeigen.
// Welche Züge möglich sind, kommt ausschließlich aus api_legal.
import { ersetze, h } from './dom';
import type { Engine } from './engine';
import { CHARAKTER, gegnerName } from './einstellungen';
import { oeffneFenster } from './fenster';
import {
  FARBEN, gruppen, karte, kartenKnopf, kartenObjekt, kartenText, kurzregel, regelAbschnitt, regelText, ruecken, trumpfText,
  trumpfZeichen,
} from './karten';
import type { Aktion, Antwort, Ereignis, Export, Karte, Legal, Rundenende, Stand, Wolke, Zug, Zustand } from './protokoll';
import { oeffneRegeln, regelAnker } from './seiten';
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
  nochmal: () => void;
  // „Regeln“ und „Menü“ für die obere Zeile
  knoepfe: () => HTMLElement[];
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
  // Steht der eigenen Meldung voran, bis du wieder gehandelt hast (Weitergabe, Fortsetzen).
  private notiz = '';
  // Die Notiz füllt die Meldung allein (nach einer Wolke): sonst passen auf schmalen Bildschirmen keine zwei Zeilen.
  private notizAllein = false;
  // Kurzform der letzten eigenen Weitergabe, falls im selben Stich noch die Wolke wirkt.
  private tauschKurz = '';
  // Durch die Weitergabe erhaltene Karte, in der Hand markiert.
  private erhalten: number | null = null;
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
  // Ein Bot-Zug ist bei der Engine in Arbeit; „Weiter“ lässt die Suche dann mit den bisher gerechneten Welten entscheiden.
  private rechnet = false;
  private frei = 0;
  private beendet = false;
  private abbrecher = new Set<() => void>();

  private teile = {
    status: h('header', { class: 'status' }),
    mitte: h('div', { class: 'mitte' }),
    meldung: h('div', { class: 'meldung', role: 'status', 'data-testid': 'meldung' }),
    handeln: h('section', { class: 'handeln', 'aria-label': 'Aktion' }),
    hand: h('section', { class: 'hand', 'aria-label': 'Deine Hand' }),
    entscheidung: h('section', { class: 'entscheidung' }),
  };
  private stand = { runde: h('strong', { 'data-testid': 'runde' }), summe: h('span', { 'data-testid': 'summe' }), trumpf: h('div', { class: 'trumpf-feld' }) };
  // Zellen des Blocks je Sitz; sie bleiben stehen, damit eine neue Karte genau einmal hereingleitet.
  private spalten: Record<'kopf' | 'ansage' | 'stiche' | 'lage' | 'punkte' | 'slot', HTMLElement>[] = [];
  private groesse = new ResizeObserver(() => requestAnimationFrame(() => {
    if (this.teile.hand.isConnected && !this.tafel) this.male();
  }));
  // Hochkant: die Fläche der Hand, einmal je Runde und Fenstergröße bestimmt.
  private flaeche: { fuer: string; hoehe: number; karte: number } | null = null;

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
      if (!this.z.spielende) {
        this.notiz = this.opt.stand ? 'Partie fortgesetzt.' : '';
        this.meldung = `${this.notiz ? `${this.notiz} ` : ''}${this.rundenText(this.z.runde)}`;
      }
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
    this.groesse.disconnect();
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
        this.notiz = this.tauschKurz = '';
        this.notizAllein = false;
        this.erhalten = null;
        const zug = await this.rufe<Zug>({ typ: 'apply', aktion });
        await this.sichere();
        await this.zeige(zug, true);
      } else {
        this.male();
        // Die Suche darf so lange rechnen, wie die Anzeige ohnehin noch steht; die Engine begrenzt den Wert.
        const zeitMs = Math.max(0, Math.round(this.frei - Date.now()));
        this.rechnet = true;
        const zug = await this.rufe<Zug>({ typ: 'botStep', zeitMs }).finally(() => { this.rechnet = false; });
        await this.sichere();
        await this.zeige(zug, false);
      }
    }
  }

  private frage(legal: Legal): Promise<number> {
    this.handWahl = this.ansageWahl = this.dialogWahl = null;
    // Alles, was weder Ansage noch Ausspielen ist, wird als Entscheidung mit eigenem Feld gezeigt.
    const sonst = legal.aktionen.filter((a) => a.typ !== 'karte' && a.typ !== 'ansage');
    this.dialog = sonst.length ? { titel: TITEL[sonst[0].typ] ?? 'Deine Entscheidung', aktionen: sonst, abbrechbar: false } : null;
    const zug = this.zugText(legal);
    if (this.notizAllein) this.meldung = this.notiz;
    else if (zug) this.meldung = this.notiz ? `${this.notiz} ${zug}` : zug;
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

  // Die Meldung zum eigenen Zug; bei Entscheidungen spricht deren Feld.
  private zugText(legal: Legal): string {
    if (legal.aktionen.some((a) => a.typ === 'ansage')) return 'Du sagst an: Wie viele Stiche machst du?';
    if (!legal.aktionen.some((a) => a.typ === 'karte')) return '';
    const { karten, farbe } = this.z.stich;
    if (!karten.length) return 'Du eröffnest den Stich.';
    return farbe ? `Du bist am Zug. Gefragt ist ${FARBEN[farbe].name}.` : 'Du bist am Zug.';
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
        this.meldung = `${this.tut(e.spieler, 'legst', 'legt')}: ${kartenText(e.karte)}.${
          e.spieler !== ich && kurzregel(e.karte) ? ` ${kurzregel(e.karte)}.` : ''}`;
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
        this.tauschKurz = `Du gibst ${kartenText(e.gegeben)}, erhältst ${kartenText(e.erhalten)}.`;
        this.meldung = this.notiz;
        this.erhalten = e.erhalten.id;
        if (danach) this.z.hand = danach.hand;
        return d * 2;
      case 'wolke': {
        this.z.ansagen[e.spieler] = e.ansage;
        this.z.wolke = { spieler: e.spieler, von: e.von, auf: e.ansage };
        const [du, er] = e.ansage > e.von ? ['erhöhst', 'erhöht'] : ['senkst', 'senkt'];
        const verb = e.spieler === ich ? du : er;
        const satz = `${this.tut(e.spieler, 'hast', 'hat')} mit der Wolke gewonnen und ${verb} auf ${e.ansage}.`;
        this.meldung = this.tauschKurz ? `${this.notiz} ${satz}` : satz;
        // Bleibt bis zum eigenen Zug stehen; lag der Jongleur im selben Stich, zusammen mit der Weitergabe in Kurzform.
        this.notiz = this.tauschKurz ? `${this.tauschKurz} Wolke: ${this.name(e.spieler)} ${verb} auf ${e.ansage}.` : satz;
        this.notizAllein = true;
        return d * 2;
      }
    }
  }

  private async rundentafel(e: Rundenende): Promise<void> {
    this.z.punkte = e.gesamt;
    this.notiz = this.tauschKurz = '';
    this.notizAllein = false;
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
    const sitze = [...Array(this.z.spieler).keys()];
    this.spalten = sitze.map((p) => {
      const zelle = (tag: 'td' | 'th', feld: string) => h(tag, { 'data-sitz': p, 'data-feld': feld, scope: tag === 'th' ? 'col' : undefined });
      return {
        kopf: zelle('th', 'kopf'), ansage: zelle('td', 'ansage'), stiche: zelle('td', 'stiche'), lage: zelle('td', 'lage'),
        punkte: zelle('td', 'punkte'), slot: zelle('td', 'slot'),
      };
    });
    const zeile = (name: string, feld: 'ansage' | 'stiche' | 'lage' | 'punkte' | 'slot') =>
      h('tr', { class: `z-${feld}` }, h('th', { scope: 'row' }, name), ...this.spalten.map((s) => s[feld]));
    ersetze(t.mitte,
      h('table', { class: 'block', 'aria-label': 'Anschreibeblock' },
        h('thead', {}, h('tr', {}, h('td', {}), ...this.spalten.map((s) => s.kopf))),
        h('tbody', {}, zeile('Ansage', 'ansage'), zeile('Stiche', 'stiche'), zeile('Stand', 'lage'), zeile('Punkte', 'punkte'),
          zeile('Stich', 'slot'))),
      h('div', { class: 'randnotiz' }));
    ersetze(t.status,
      h('div', { class: 'stand' }, this.stand.runde, this.stand.summe,
        h('span', { 'data-testid': 'gegner' }, `gegen ${gegnerName(this.opt.stufe)}`)),
      this.stand.trumpf,
      h('nav', { 'aria-label': 'Spielmenü' }, ...this.opt.knoepfe()));
    ersetze(this.ziel, h('div', { class: 'tisch' }, t.status, t.mitte, t.meldung, t.handeln, t.hand, t.entscheidung));
    this.groesse.disconnect();
    this.groesse.observe(t.hand);
    this.groesse.observe(t.hand.parentElement!);
    this.male();
  }

  private male(): void {
    if (this.tafel) {
      this.maleTafel();
      return;
    }
    if (!this.teile.status.isConnected) return;
    const entscheidet = Boolean(this.antworte && this.dialog);
    const tisch = this.teile.status.parentElement!;
    tisch.classList.toggle('entscheidet', entscheidet);
    tisch.classList.toggle('ansagt', Boolean(this.antworte && this.legal?.aktionen.some((a) => a.typ === 'ansage')));
    this.messeZahlen(tisch);
    this.maleStatus();
    this.maleBlock();
    this.maleMeldung();
    this.maleHandeln();
    this.maleEntscheidung();
    this.maleHand();
  }

  // Raster der Ansage: so viele Spalten wie Platz ist; der Bestätigungsknopf füllt den Rest der letzten Reihe oder eine
  // eigene. Die Höhe gilt für die ganze Runde, damit beim Wechsel der Spielphase nichts springt.
  private messeZahlen(tisch: HTMLElement): void {
    const anzahl = this.z.runde + 1;
    const spalten = Math.max(1, Math.floor((this.teile.handeln.clientWidth + RASTER) / (KLEINSTE + RASTER)));
    const frei = (spalten - (anzahl % spalten)) % spalten;
    const spanne = frei >= 2 ? frei : spalten;
    const reihen = Math.ceil(anzahl / spalten) + (frei >= 2 ? 0 : 1);
    tisch.style.setProperty('--spalten', String(spalten));
    tisch.style.setProperty('--spanne', String(spanne));
    tisch.style.setProperty('--zahlen', `${reihen * (KLEINSTE + RASTER) - RASTER}px`);
  }

  private maleTafel(): void {
    const t = this.tafel!;
    const sitze = [...Array(this.z.spieler).keys()];
    // Absteigend nach Punkten; die Sortierung ist stabil, bei Gleichstand bleibt die Sitzfolge.
    const nachPunkten = (werte: number[]) => [...sitze].sort((a, b) => werte[b] - werte[a]);
    if (t.art === 'runde') {
      const { e } = t;
      ersetze(this.ziel, h('div', { class: 'rundenblatt' },
        h('header', { class: 'status' }, h('div', { class: 'stand' }), h('nav', { 'aria-label': 'Spielmenü' }, ...this.opt.knoepfe())),
        h('section', { class: 'tafel', 'data-testid': 'rundenende' },
          h('h2', {}, `Runde ${e.runde} von ${this.z.runden} beendet`),
          h('table', {},
            h('thead', {}, h('tr', {}, ...['Spieler', 'Ansage', 'Stiche', 'Runde', 'Gesamt'].map((s) => h('th', { scope: 'col' }, s)))),
            h('tbody', {}, ...nachPunkten(e.gesamt).map((p) => h('tr', { class: p === this.z.mensch ? 'ich' : '' },
              h('th', { scope: 'row' }, `${platz(e.gesamt, p)}. ${this.name(p)}`),
              h('td', { 'data-feld': 'ansage', 'data-sitz': p }, ansageText(e.ansagen[p], p, e.wolke)),
              h('td', {}, String(e.stiche[p])),
              h('td', {}, punkte(e.punkte[p], true)),
              h('td', {}, punkte(e.gesamt[p])))))),
          h('button', { type: 'button', class: 'haupt', 'data-testid': 'naechste', onclick: () => this.weiter?.() },
            t.letzte ? 'Zum Endstand' : 'Nächste Runde'))));
      return;
    }
    ersetze(this.ziel, ...this.zertifikat(nachPunkten(this.z.punkte)));
  }

  // Der Endstand passt auf einen Bildschirm, damit ein Bildschirmfoto alles zeigt; nur die Knöpfe dürfen darunter liegen.
  private zertifikat(reihe: number[]): HTMLElement[] {
    const { punkte: werte, sieger = [], spieler, runden, mensch } = this.z;
    const gewonnen = sieger.includes(mensch);
    const gegner = gegnerName(this.opt.stufe);
    const rang = platz(werte, mensch);
    const geteilt = werte.filter((w) => w === werte[mensch]).length > 1;
    const satz = geteilt ? `Geteilter ${rang}. Platz gegen ${gegner}.`
      : rang === 1 ? `Du hast ${gegner} besiegt – Platz 1 von ${spieler}.`
        : `Platz ${rang} von ${spieler} gegen ${gegner}.`;
    const angabe = (name: string, wert: string) => [h('dt', {}, name), h('dd', {}, wert)];
    return [
      h('article', { class: `zertifikat${gewonnen ? ' sieg' : ''}`, 'data-testid': 'spielende' },
        h('div', { class: 'z-kopf' },
          h('p', { class: 'z-name' }, 'Neurozard'),
          h('h1', { 'data-testid': 'ergebnis' }, satz)),
        h('table', {},
          h('thead', {}, h('tr', {}, ...['Platz', 'Spieler', 'Punkte', ''].map((s) => h('th', { scope: 'col' }, s)))),
          h('tbody', {}, ...reihe.map((p) => h('tr', { class: `${p === mensch ? 'ich' : ''}${sieger.includes(p) ? ' sieger' : ''}` },
            h('td', {}, `${platz(werte, p)}.`),
            h('th', { scope: 'row' }, this.name(p)),
            h('td', {}, punkte(werte[p])),
            h('td', {}, sieger.includes(p) ? 'Sieg' : ''))))),
        h('div', { class: 'z-fuss' },
          h('dl', {},
            ...angabe('Gegner', `${spieler - 1} × ${CHARAKTER[this.opt.stufe]} (${this.opt.stufe})`),
            ...angabe('Spieler', String(spieler)),
            ...angabe('Runden', String(runden)),
            ...angabe('Datum', new Date().toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric' }))),
          // Der Lehrling spielt nach Faustregeln, nur die anderen beiden mit dem Modell.
          h('p', {}, `Neurozard · ${this.opt.stufe === 'leicht' ? 'ohne neuronales Netz' : 'Modell spezialist-v1'}`),
          h('p', {}, 'neurozard.github.io'))),
      h('div', { class: 'z-knoepfe' },
        h('button', { type: 'button', class: 'haupt', 'data-testid': 'neu', onclick: this.opt.nochmal }, 'Neue Partie'),
        h('button', { type: 'button', 'data-testid': 'zum-start', onclick: this.opt.verlassen }, 'Zum Start')),
    ];
  }

  private maleStatus(): void {
    const z = this.z;
    this.stand.runde.textContent = `Runde ${z.runde} von ${z.runden}`;
    const angesagt = z.ansagen.reduce<number>((summe, a) => summe + (a ?? 0), 0);
    this.stand.summe.textContent = `Angesagt ${angesagt} von ${z.runde}`;
    const aufgedeckt = z.trumpfkarte;
    const genommen = z.werwolf !== null;
    let knopf: HTMLElement = h('span', { class: 'stapel', 'aria-hidden': 'true' }, ruecken());
    if (aufgedeckt) {
      const bild = karte(aufgedeckt);
      if (genommen) bild.classList.add('genommen');
      knopf = h('button', {
        type: 'button', class: 'stapel', 'data-fokus': 'aufgedeckt',
        'aria-label': `Aufgedeckt: ${aufgedeckt.name}${genommen ? ', vom Werwolf genommen' : ''}`,
        onclick: () => zeigeRegel(aufgedeckt),
      }, bild);
    }
    ersetze(this.stand.trumpf, knopf, h('div', {}, h('span', { class: 'klein' }, 'Trumpf'), trumpfZeichen(z.trumpf)));
  }

  private maleBlock(): void {
    const z = this.z;
    const dran = this.stichEnde ? -1 : z.amZug;
    const karten = z.stich.karten;
    this.spalten.forEach((s, p) => {
      // Ein Bombenstich hat keinen Gewinner.
      const gewinnt = Boolean(this.stichEnde && !this.stichEnde.bombe && p === this.stichEnde.gewinner);
      const klasse = `${p === z.mensch ? 'ich' : ''}${p === dran ? ' dran' : ''}`;
      for (const zelle of Object.values(s)) zelle.className = klasse;
      if (p === dran) s.kopf.setAttribute('aria-current', 'true');
      else s.kopf.removeAttribute('aria-current');
      ersetze(s.kopf,
        h('span', { class: 'platz' }, `${platz(z.punkte, p)}.`), ' ',
        h('span', { class: 'name' }, this.name(p)), ' ',
        h('span', { class: 'geber' }, p === z.geber ? 'Geber' : ''));
      const ansage = z.ansagen[p];
      s.ansage.textContent = ansageText(ansage, p, z.wolke);
      s.ansage.classList.toggle('gewolkt', z.wolke?.spieler === p);
      s.stiche.textContent = String(z.stiche[p]);
      s.lage.textContent = lage(ansage, z.stiche[p]);
      s.punkte.textContent = punkte(z.punkte[p]);

      const gelegt = karten.findIndex((g) => g.spieler === p);
      const g = karten[gelegt];
      s.slot.classList.toggle('gewinnt', gewinnt);
      const schluessel = g ? `${g.karte.id} ${kartenText(g.karte)}` : '';
      let platzhalter = s.slot.querySelector<HTMLElement>('.ablage');
      if (!platzhalter || platzhalter.dataset.karte !== schluessel) {
        platzhalter = h('div', { class: 'ablage', 'data-karte': schluessel }, g ? this.stichKarte(g.karte) : null);
        ersetze(s.slot, platzhalter, h('span', { class: 'wort' }));
      }
      s.slot.querySelector('.wort')!.textContent = gewinnt ? 'gewinnt' : gelegt === 0 ? 'zuerst' : '';
    });
    const notiz = this.teile.mitte.querySelector<HTMLElement>('.randnotiz')!;
    // Bis zum ersten Stich; solange der Mensch noch den Trumpf bestimmt, erklärt es dessen Entscheidung.
    ersetze(notiz, z.werwolf !== null && !z.letzterStich && !(z.werwolf === z.mensch && z.trumpf === null) ? this.werwolfText() : null);
  }

  private stichKarte(k: Karte): HTMLElement {
    return kartenKnopf(k, { fokus: `stich-${k.id}`, onclick: () => zeigeRegel(k) });
  }

  private werwolfText(): HTMLElement | null {
    const { werwolf, trumpfkarte, trumpf, mensch } = this.z;
    if (werwolf === null || !trumpfkarte) return null;
    const neu = kartenObjekt(trumpfkarte);
    const text = werwolf === mensch && trumpf === null
      ? `Du hattest den Werwolf und hast dafür ${neu} bekommen, auf deiner Hand mit „neu“ markiert.`
      : `${this.tut(werwolf, 'hast', 'hat')} mit dem Werwolf ${neu} genommen. ${
        trumpf === null ? 'Der Trumpf wird gewählt.' : `Trumpf jetzt: ${trumpfText(trumpf)}.`}`;
    return h('p', { class: 'werwolf', 'data-testid': 'werwolf' }, text);
  }

  // Die markierte Karte erklärt sich in der Meldungszeile.
  private maleMeldung(): void {
    const gewaehlt = this.dialog ? undefined : this.z.hand.find((k) => k.id === this.handWahl);
    if (gewaehlt) ersetze(this.teile.meldung, beschreibung(gewaehlt));
    else ersetze(this.teile.meldung, h('p', {}, this.meldung));
  }

  private letzterStichKnopf(): HTMLElement {
    return h('button', {
      type: 'button', 'data-testid': 'letzter', 'data-fokus': 'letzter', disabled: !this.z.letzterStich,
      onclick: () => this.zeigeLetztenStich(),
    }, 'Letzter Stich');
  }

  private zeigeLetztenStich(): void {
    const stich = this.z.letzterStich;
    if (!stich) return;
    oeffneFenster('Letzter Stich', 'letzter-stich', () => [
      h('div', { class: 'stichreihe' }, ...stich.karten.map((g, i) => {
        const gewinnt = !stich.bombe && g.spieler === stich.gewinner;
        return h('figure', { class: gewinnt ? 'gewinnt' : '' },
          karte(g.karte),
          h('figcaption', {}, h('b', {}, this.name(g.spieler)),
            h('span', {}, gewinnt ? (g.spieler === this.z.mensch ? 'gewinnst' : 'gewinnt') : i === 0 ? 'zuerst' : '')));
      })),
      h('p', {}, stich.bombe ? 'Bombe: Der Stich zählte für niemanden.' : `${this.tut(stich.gewinner, 'hast', 'hat')} den Stich gewonnen.`),
    ]);
  }

  private maleHandeln(): void {
    const ziel = this.teile.handeln;
    if (this.antworte && this.dialog) {
      ersetze(ziel);
    } else if (!this.antworte || !this.legal) {
      ersetze(ziel,
        h('p', { class: 'zeile' }, this.z.menschAmZug || this.stichEnde ? '' : `${this.name(this.z.amZug)} ist am Zug`),
        h('div', { class: 'knopfzeile' }, this.letzterStichKnopf(), h('button', {
          type: 'button', class: 'weiter', 'data-testid': 'weiter', 'data-fokus': 'weiter',
          onclick: () => {
            this.frei = 0;
            this.weiter?.();
            if (this.rechnet) void this.engine.sende({ typ: 'beeilen' });
          },
        }, 'Weiter')));
    } else if (this.legal.aktionen.some((a) => a.typ === 'ansage')) {
      ersetze(ziel, this.maleAnsage(this.legal));
    } else {
      const gesperrt = this.z.hand.some((k) => !this.aktionenZu(k.name).length);
      const farbe = this.z.stich.farbe;
      ersetze(ziel,
        gesperrt && farbe ? h('p', { class: 'zeile grund', 'data-testid': 'grund' }, `Du musst ${FARBEN[farbe].name} bedienen.`)
          : h('p', { class: 'zeile' }, this.handWahl === null ? 'Wähle eine Karte.' : ''),
        h('div', { class: 'knopfzeile' }, this.letzterStichKnopf(), h('button', {
          type: 'button', class: 'haupt', 'data-testid': 'spielen', 'data-fokus': 'spielen',
          disabled: this.handWahl === null, onclick: () => this.spieleKarte(),
        }, 'Karte spielen')));
    }
  }

  // Antippen markiert die Zahl; noch einmal antippen oder der Knopf sagt sie an.
  private maleAnsage(legal: Legal): HTMLElement {
    const zahlen = [
      ...legal.aktionen.map((a) => ({ wert: a.wert!, aktion: a as Aktion | null })),
      ...legal.gesperrt.map((g) => ({ wert: g.wert, aktion: null })),
    ].sort((a, b) => a.wert - b.wert);
    const gewaehlt = legal.aktionen.find((a) => a.id === this.ansageWahl);
    const gesperrt = legal.gesperrt.map((g) => g.wert).join(', ');
    return h('div', { class: 'ansage', role: 'group', 'aria-label': 'Ansage', 'data-testid': 'ansage' },
      h('p', { class: 'frage' }, gesperrt ? `Deine Ansage? ${gesperrt} geht nicht: Summe wäre ${this.z.runde}.` : 'Wie viele Stiche machst du?'),
      h('div', { class: 'zahlen' },
        ...zahlen.map(({ wert, aktion }) => h('button', {
          type: 'button',
          class: aktion ? (aktion.id === this.ansageWahl ? 'gewaehlt' : '') : 'gesperrt',
          'aria-pressed': aktion ? String(aktion.id === this.ansageWahl) : undefined,
          'aria-label': aktion ? aktion.text : `${wert} ist gesperrt`,
          'data-testid': aktion ? undefined : 'gesperrt',
          'data-fokus': `ansage-${wert}`,
          disabled: !aktion,
          onclick: () => {
            if (this.ansageWahl === aktion!.id) this.antworte?.(aktion!.id);
            else {
              this.ansageWahl = aktion!.id;
              this.male();
            }
          },
        }, String(wert))),
        h('button', {
          type: 'button', class: 'haupt', 'data-testid': 'ansagen', 'data-fokus': 'ansagen',
          disabled: !gewaehlt, onclick: () => this.antworte?.(gewaehlt!.id),
        }, gewaehlt ? gewaehlt.text : 'Zahl wählen',
        !gewaehlt && gesperrt ? h('small', {}, `${gesperrt} gesperrt`) : null)));
  }

  // Entscheidungen: Was ist passiert, was wählst du, was folgt. Die Hand darunter bleibt sichtbar.
  private maleEntscheidung(): void {
    const ziel = this.teile.entscheidung;
    const d = this.antworte ? this.dialog : null;
    if (!d) {
      ersetze(ziel);
      ziel.removeAttribute('data-testid');
      ziel.removeAttribute('aria-label');
      return;
    }
    ziel.setAttribute('data-testid', 'dialog');
    ziel.setAttribute('aria-label', d.titel);
    // Mehrere verschiedene Karten zur Wahl: Gewählt wird in der Hand, erst markieren, dann bestätigen.
    const ausHand = waehltKarten(d);
    const gewaehlt = d.aktionen.find((a) => a.id === this.dialogWahl);
    const { passiert, wahl, folgt } = this.erklaerung(d);
    const satz = (art: string, inhalt: HTMLElement | string) => typeof inhalt === 'string' ? h('p', { class: art }, inhalt) : inhalt;
    ersetze(ziel,
      h('h2', {}, d.titel),
      satz('passiert', passiert),
      satz('auftrag', wahl),
      ausHand ? null : h('div', { class: 'optionen' }, ...d.aktionen.map((a) => this.optionsKnopf(a))),
      satz('folgt', folgt),
      gewaehlt?.karte ? beschreibung(gewaehlt.karte) : null,
      ausHand ? h('button', {
        type: 'button', class: 'haupt', 'data-testid': 'bestaetigen', 'data-fokus': 'bestaetigen',
        disabled: !gewaehlt, onclick: () => this.antworte?.(gewaehlt!.id),
      }, gewaehlt ? gewaehlt.text : 'Karte in der Hand wählen') : null,
      d.abbrechbar ? h('button', {
        type: 'button', 'data-fokus': 'abbrechen',
        onclick: () => {
          this.dialog = null;
          this.male();
        },
      }, 'Andere Karte wählen') : null);
  }

  private erklaerung(d: Auswahl): { passiert: HTMLElement | string; wahl: string; folgt: string } {
    const z = this.z;
    const a = d.aktionen[0];
    switch (a.typ) {
      case 'trumpf':
        return {
          passiert: `Du gibst, aufgedeckt ist ${z.trumpfkarte ? kartenObjekt(z.trumpfkarte) : 'eine Sonderkarte'}.`,
          wahl: 'Wähle die Trumpffarbe.',
          folgt: 'Sie gilt für diese Runde; danach wird angesagt.',
        };
      case 'werwolf':
        return {
          passiert: this.werwolfText() ?? '',
          wahl: 'Wähle den Trumpf: eine Farbe oder keinen.',
          folgt: 'Er gilt für diese Runde; danach wird angesagt.',
        };
      case 'weitergabe':
        return {
          passiert: 'Im Stich lag der Jongleur.',
          wahl: 'Wähle eine Karte aus deiner Hand.',
          folgt: `Alle geben gleichzeitig weiter: Bot 1 bekommt deine Karte, du eine von Bot ${z.spieler - 1}.`,
        };
      case 'wolke': {
        const ansage = z.ansagen[z.mensch] ?? 0;
        const grenze = d.aktionen.length > 1 ? '' : ansage === 0 ? ' Weniger als 0 geht nicht.' : ` Mehr als ${z.runde} geht nicht.`;
        return {
          passiert: `Du hast den Stich mit der Wolke gewonnen (Ansage ${ansage}, Stiche ${z.stiche[z.mensch]}).`,
          wahl: `Ändere deine Ansage um eins.${grenze}`,
          folgt: 'Die neue Ansage zählt für die Punkte dieser Runde.',
        };
      }
      default: {
        const name = a.karte!.name;
        const [wahl, folgt] = name === 'Gestaltwandler'
          ? ['Zauberer oder Narr?', 'Er zählt dann genau wie die gewählte Karte.']
          : name === 'Wolke'
            ? ['Wähle die Farbe, in der sie zählt.', 'Sie zählt 9¾. Gewinnst du damit den Stich, änderst du deine Ansage um eins.']
            : ['Wähle die Farbe, in der er zählt.', 'Er zählt 7½. Nach dem Stich gibt jeder eine Karte nach links weiter.'];
        return { passiert: `Du spielst ${kartenObjekt(a.karte!)}.`, wahl, folgt };
      }
    }
  }

  private optionsKnopf(a: Aktion): HTMLElement {
    const farbe = a.karte?.farbe ?? (a.trumpf && a.trumpf !== 'kein' ? a.trumpf : null);
    const text = farbe ? `${FARBEN[farbe].zeichen} ${FARBEN[farbe].name}`
      : a.trumpf === 'kein' ? 'Kein Trumpf'
        : a.karte?.als ? (a.karte.als === 'narr' ? 'Narr' : 'Zauberer')
          : a.text;
    return h('button', {
      type: 'button', class: farbe ? `farbe-${farbe}` : '', 'aria-label': a.text, 'data-testid': 'option', 'data-fokus': `option-${a.id}`,
      onclick: () => this.antworte?.(a.id),
    }, text);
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

  // Hochkant liegt die Hand am unteren Rand und ist nur so hoch, wie ihre Karten zu Rundenbeginn brauchen; der freie Platz
  // bleibt zwischen Block und Meldung. Die Höhe gilt für die ganze Runde, damit Meldung und Aktion stehen bleiben.
  private handFlaeche(breite: number, polster: number): { hoehe: number; karte: number } {
    const t = this.teile;
    const tisch = t.hand.parentElement!;
    const hoehe = (el: Element | null) => (el as HTMLElement).offsetHeight;
    const block = hoehe(t.mitte.querySelector('.block'));
    const fuer = `${this.z.runde} ${tisch.clientWidth} ${tisch.clientHeight} ${block}`;
    if (this.flaeche?.fuer !== fuer) {
      const stil = getComputedStyle(tisch);
      const mitte = block + hoehe(t.mitte.querySelector('.randnotiz')) + parseFloat(getComputedStyle(t.mitte).rowGap);
      const belegt = hoehe(t.status) + mitte + hoehe(t.meldung) + hoehe(t.handeln) + 4 * parseFloat(stil.rowGap);
      const frei = tisch.clientHeight - parseFloat(stil.paddingBottom) - belegt - polster;
      const a = ordne(gruppen(this.z.hand, this.z.trumpf), breite, frei);
      const reihen = Math.max(1, a.reihen.length);
      this.flaeche = { fuer, hoehe: reihen * a.hoehe + (reihen - 1) * LUECKE, karte: a.hoehe };
    }
    // Immer setzen: Nach einer Rundentafel steht der Tisch neu im Dokument.
    tisch.style.setProperty('--handhoehe', `${this.flaeche.hoehe + polster}px`);
    return this.flaeche;
  }

  private maleHand(): void {
    const ziel = this.teile.hand;
    const spielt = Boolean(this.antworte && !this.dialog && this.legal?.aktionen.some((a) => a.typ === 'karte'));
    const weitergabe = this.antworte && this.dialog && waehltKarten(this.dialog) ? this.dialog : null;
    const stil = getComputedStyle(ziel);
    const breite = ziel.clientWidth - parseFloat(stil.paddingLeft) - parseFloat(stil.paddingRight);
    const polster = parseFloat(stil.paddingTop) + parseFloat(stil.paddingBottom);
    const flaeche = matchMedia(QUER).matches
      ? { hoehe: ziel.clientHeight - polster, karte: HOECHSTE }
      : this.handFlaeche(breite, polster);
    const anordnung = ordne(gruppen(this.z.hand, this.z.trumpf), breite, flaeche.hoehe, flaeche.karte);
    ziel.style.setProperty('--kartenbreite', `${anordnung.breite}px`);
    ziel.style.setProperty('--kartenhoehe', `${anordnung.hoehe}px`);
    ersetze(ziel, ...anordnung.reihen.map((reihe) => h('div', { class: 'reihe' }, ...reihe.map(({ k, neueGruppe }) => {
      const moeglich = spielt && this.aktionenZu(k.name).length > 0;
      const aktion = weitergabe?.aktionen.find((a) => a.karte?.id === k.id)
        ?? weitergabe?.aktionen.find((a) => a.karte?.name === k.name);
      const knopf = kartenKnopf(k, {
        fokus: `hand-${k.id}`,
        gewaehlt: k.id === this.handWahl,
        onclick: () => {
          if (aktion) {
            if (this.handWahl === k.id) this.antworte?.(aktion.id);
            else {
              this.handWahl = k.id;
              this.dialogWahl = aktion.id;
              this.male();
            }
          } else if (!moeglich) zeigeRegel(k);
          else if (this.handWahl === k.id) this.spieleKarte();
          else {
            this.handWahl = k.id;
            this.male();
          }
        },
      });
      if (neueGruppe) knopf.classList.add('neue-gruppe');
      if (anordnung.hoehe < 70) knopf.classList.add('flach');
      if (anordnung.hoehe < 54) knopf.classList.add('winzig');
      if (anordnung.hoehe >= 92 && anordnung.breite >= 62) knopf.classList.add('weit');
      if (aktion) knopf.setAttribute('data-testid', 'option');
      if (spielt && !moeglich) {
        knopf.classList.add('gedimmt');
        knopf.setAttribute('aria-label', `${kartenText(k)}, jetzt nicht spielbar`);
      }
      // Die Karte, die der eigene Werwolf eingetauscht hat, oder die aus der Weitergabe.
      const durch = this.z.werwolf === this.z.mensch && k.id === this.z.trumpfkarte?.id ? 'den Werwolf'
        : k.id === this.erhalten ? 'die Weitergabe' : null;
      if (durch) {
        // Zahl und Zeichen nebeneinander, damit „neu“ darüber Platz hat.
        knopf.classList.add('neu', 'flach');
        knopf.setAttribute('aria-label', `${kartenText(k)}, neu durch ${durch}`);
        knopf.append(h('span', { class: 'neu-wort' }, 'neu'));
      }
      return knopf;
    }))));
  }
}

const RASTER = 4;
const LUECKE = 3;
const GRUPPENABSTAND = 8;
const KLEINSTE = 44;
const BREITESTE = 76;
const HOECHSTE = 112;
// Dieselbe Bedingung wie für das Querformat in stil.css.
const QUER = '(orientation: landscape) and (min-width: 640px)';

interface Platz {
  k: Karte;
  neueGruppe: boolean;
}

// Eine Reihe je Gruppe. Reicht die Höhe nicht (viele Karten, quer), teilen sich benachbarte Gruppen eine Reihe.
function ordne(teile: Karte[][], breite: number, hoehe: number, hoechste = HOECHSTE): { reihen: Platz[][]; breite: number; hoehe: number } {
  const jeReihe = Math.max(1, Math.floor((breite + LUECKE) / (KLEINSTE + LUECKE)));
  const hoechstens = Math.max(1, Math.floor((hoehe + LUECKE) / (KLEINSTE + LUECKE)));
  const inReihen = (karten: Platz[]) => Array.from({ length: Math.ceil(karten.length / jeReihe) },
    (_, i) => karten.slice(i * jeReihe, (i + 1) * jeReihe));
  const alsPlaetze = (g: Karte[]) => g.map((k) => ({ k, neueGruppe: false }));
  const passt = (r: Platz[]) => r.length * (KLEINSTE + LUECKE) - LUECKE + r.filter((p) => p.neueGruppe).length * GRUPPENABSTAND <= breite;
  let reihen = teile.flatMap((g) => inReihen(alsPlaetze(g)));
  while (reihen.length > hoechstens) {
    // Das kürzeste passende Nachbarpaar zusammenlegen; passt keines, laufen die Karten einfach durch.
    let beste: { i: number; reihe: Platz[] } | null = null;
    for (let i = 0; i + 1 < reihen.length; i++) {
      const [erste, ...rest] = reihen[i + 1];
      const reihe = [...reihen[i], { ...erste, neueGruppe: true }, ...rest];
      if (passt(reihe) && (!beste || reihe.length < beste.reihe.length)) beste = { i, reihe };
    }
    if (!beste) {
      reihen = inReihen(alsPlaetze(teile.flat()));
      break;
    }
    reihen.splice(beste.i, 2, beste.reihe);
  }
  const breiteste = Math.min(...reihen.map((r) =>
    (breite - (r.length - 1) * LUECKE - r.filter((p) => p.neueGruppe).length * GRUPPENABSTAND) / r.length), BREITESTE);
  const hoch = Math.max(KLEINSTE, Math.floor(Math.min((hoehe - (reihen.length - 1) * LUECKE) / Math.max(1, reihen.length), hoechste)));
  // Hohe Karten werden mit der Höhe breiter; niedrige behalten die Breite, die ihr Text braucht.
  return { reihen, breite: Math.max(KLEINSTE, Math.floor(Math.min(breiteste, Math.max(60, hoch * 0.8)))), hoehe: hoch };
}

// Link zum Abschnitt der Regeln; `vorher` schließt etwa das Kartenfenster.
function regelLink(k: Karte, text: string, vorher?: () => void): HTMLElement {
  const titel = regelAbschnitt(k);
  return h('a', {
    href: `#${regelAnker(titel)}`, class: 'regellink', 'data-testid': 'regellink',
    onclick: (e: MouseEvent) => {
      e.preventDefault();
      vorher?.();
      oeffneRegeln(titel);
    },
  }, text);
}

function zeigeRegel(k: Karte): void {
  oeffneFenster(k.name, 'kartenregel', (zu) => [
    h('div', { class: 'regelkarte' }, karte(k), h('p', {}, `${regelText(k)}.`)),
    h('p', {}, regelLink(k, `Zur Regel: ${regelAbschnitt(k)}`, zu)),
  ]);
}

function beschreibung(k: Karte): HTMLElement {
  return h('p', { class: 'beschreibung', 'data-testid': 'beschreibung' },
    h('strong', {}, k.name), ' – ', h('span', {}, regelText(k)), ' ', regelLink(k, 'Regel ›'));
}

function waehltKarten(d: Auswahl): boolean {
  return new Set(d.aktionen.map((a) => a.karte?.id)).size > 1;
}

// Ansage eines Sitzes; nach einer Wolke beim Gewinner „vorher → nachher“.
function ansageText(ansage: number | null, sitz: number, wolke: Wolke | null): string {
  if (ansage === null) return '–';
  return wolke?.spieler === sitz ? `${wolke.von} → ${wolke.auf}` : String(ansage);
}

// Ansage gegen Stiche in einem Wort.
function lage(ansage: number | null, stiche: number): string {
  if (ansage === null) return '–';
  if (stiche === ansage) return 'passt';
  return stiche < ansage ? `fehlt ${ansage - stiche}` : `über ${stiche - ansage}`;
}

// Gleiche Punkte teilen sich den Platz.
function platz(werte: number[], sitz: number): number {
  return 1 + werte.filter((w) => w > werte[sitz]).length;
}

function punkte(n: number, vorzeichen = false): string {
  const s = String(Math.abs(n));
  return n < 0 ? `−${s}` : vorzeichen && n > 0 ? `+${s}` : s;
}
