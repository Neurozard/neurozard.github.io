import hinweisDatei from '../../HINWEIS.md?raw';
import { h } from './dom';
import QUELLEN from './quellen.json';

const QUELLCODE = 'https://github.com/neurozard/neurozard.github.io';
const GITHUB_DATENSCHUTZ = 'https://docs.github.com/de/site-policy/privacy-policies/github-general-privacy-statement';

const HINWEIS = hinweisDatei.replace(/^#.*$/m, '').trim();

interface Seite {
  id: string;
  titel: string;
  inhalt: () => HTMLElement[];
}

const p = (...teile: (Node | string)[]) => h('p', {}, ...teile);

// Anker eines Regelabschnitts: „Wer den Stich gewinnt“ → regel-wer-den-stich-gewinnt.
export function regelAnker(titel: string): string {
  const wort = titel.toLowerCase().replace(/ä/g, 'ae').replace(/ö/g, 'oe').replace(/ü/g, 'ue').replace(/ß/g, 'ss');
  return `regel-${wort.replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '')}`;
}

const ueberschrift = (titel: string) => h('h3', { id: regelAnker(titel) }, titel);
const abschnitt = (titel: string, ...texte: string[]) => [ueberschrift(titel), ...texte.map((t) => p(t))];

const GRUNDREGELN = ['Ziel', 'Karten', 'Runden', 'Trumpf', 'Ansage', 'Hausregel', 'Ausspielen', 'Wer den Stich gewinnt', 'Punkte'];
export const SONDERKARTEN_TITEL = ['Drache', 'Fee', 'Bombe', 'Werwolf', 'Jongleur', 'Wolke', 'Gestaltwandler'];

// Sprung zu einem Abschnitt innerhalb des Dialogs; die Adresse bleibt, wie sie ist.
function sprung(titel: string): HTMLElement {
  const anker = regelAnker(titel);
  return h('a', {
    href: `#${anker}`,
    onclick: (e: MouseEvent) => {
      e.preventDefault();
      springe(anker);
    },
  }, titel);
}

function springe(anker: string): void {
  const ziel = document.getElementById(anker);
  ziel?.scrollIntoView({ block: 'start' });
  // Für Tastatur und Vorleseprogramme: der Fokus wandert mit.
  ziel?.setAttribute('tabindex', '-1');
  ziel?.focus({ preventScroll: true });
}

function inhaltsverzeichnis(): HTMLElement {
  const liste2 = (titel: string[]) => h('ul', {}, ...titel.map((t) => h('li', {}, sprung(t))));
  return h('nav', { class: 'inhaltsverzeichnis', 'aria-label': 'Inhalt der Regeln', 'data-testid': 'regel-inhalt' },
    liste2(GRUNDREGELN),
    h('p', {}, sprung('Sonderkarten')),
    liste2(SONDERKARTEN_TITEL),
    h('p', {}, sprung('Quellen')));
}
const liste = (...punkte: string[]) => h('ul', {}, ...punkte.map((t) => h('li', {}, t)));
const aussen = (url: string, text: string) => h('a', { href: url, target: '_blank', rel: 'noopener noreferrer' }, text);

function regeln(): HTMLElement[] {
  return [
    inhaltsverzeichnis(),
    ...abschnitt('Ziel',
      'Vor jeder Runde sagt jeder an, wie viele Stiche er holen wird. Punkte gibt es vor allem dafür, genau diese Zahl zu treffen. Wer nach der letzten Runde die meisten Punkte hat, gewinnt; bei Gleichstand gibt es mehrere Sieger.'),
    ...abschnitt('Karten',
      'Das Spiel hat 67 Karten: die Werte 1 bis 13 in vier Farben (α Rot, β Gelb, γ Blau, δ Grün), vier Zauberer (W), vier Narren (N) und sieben Sonderkarten, jede einmal.'),
    ...abschnitt('Runden',
      'Zu dritt werden 20 Runden gespielt, zu viert 15, zu fünft 12 und zu sechst 10. In der ersten Runde bekommt jeder eine Karte, in jeder weiteren eine mehr. Der Geber wechselt reihum. Links vom Geber wird zuerst angesagt und zuerst ausgespielt.'),
    ...abschnitt('Trumpf', 'Nach dem Geben wird die oberste Karte des Rests aufgedeckt.'),
    liste(
      'Eine Zahlenkarte macht ihre Farbe zum Trumpf.',
      'Bei Zauberer, Drache, Werwolf, Jongleur, Wolke oder Gestaltwandler sucht der Geber eine der vier Farben aus, nachdem er seine Karten gesehen hat.',
      'Bei Narr, Fee oder Bombe gibt es keinen Trumpf.'),
    ...abschnitt('Ansage',
      'Reihum sagt jeder einmal offen an, wie viele Stiche er machen will: von keinem bis zur Zahl der Karten auf der Hand.'),
    ...abschnitt('Hausregel',
      'Alle Ansagen zusammen dürfen nicht genau die Zahl der Stiche in dieser Runde ergeben. Betroffen ist nur, wer als Letzter ansagt: Die eine Zahl, die die Summe aufgehen ließe, ist für ihn gesperrt. Beim Ansagen geht die Rechnung also nie auf.',
      'Beispiel: In Runde 5 haben die anderen zusammen 3 Stiche angesagt. Der Letzte darf dann nicht 2 sagen.'),
    ...abschnitt('Ausspielen',
      'Reihum legt jeder eine Karte in die Mitte. Den ersten Stich eröffnet der Spieler links vom Geber, jeden weiteren der Gewinner des vorigen.',
      'Die erste Karte mit einer Farbe bestimmt die Farbe des Stichs; Jongleur und Wolke zählen dabei mit der Farbe, als die sie gespielt werden. Wer eine Zahlenkarte dieser Farbe hat, muss sie bedienen oder darf stattdessen einen Zauberer, einen Narren oder eine Sonderkarte legen. Jongleur und Wolke auf der Hand zwingen nicht zum Bedienen.'),
    h('p', {}, 'Die erste Karte im Stich kann das ändern:'),
    liste(
      'Eröffnet ein Zauberer, der Drache, die Bombe oder der Gestaltwandler als Zauberer, muss in diesem Stich niemand bedienen.',
      'Eröffnet ein Narr, die Fee oder der Gestaltwandler als Narr, zählt die nächste Karte mit Farbe. Kommt vor ihr ein Zauberer, der Drache, die Bombe oder der Gestaltwandler als Zauberer, ist der Stich frei: Niemand muss mehr bedienen. Welche Farbe beim Gewinnen zählt, bestimmt trotzdem die erste Farbkarte.'),
    ...abschnitt('Wer den Stich gewinnt', 'Die erste zutreffende Zeile entscheidet:'),
    h('ol', {}, ...[
      'Liegen Drache und Fee im Stich, gewinnt die Fee.',
      'Sonst gewinnt der Drache.',
      'Sonst gewinnt der zuerst gelegte Zauberer.',
      'Sonst gewinnt der höchste Trumpf.',
      'Sonst gewinnt die höchste Karte in der Farbe des Stichs.',
      'Liegen nur Narren und Karten, die wie Narren zählen, gewinnt die erste davon.',
    ].map((t) => h('li', {}, t))),
    ...abschnitt('Punkte',
      'Wer seine Ansage genau trifft, bekommt 20 Punkte und dazu 10 je Stich. Wer daneben liegt, verliert 10 Punkte je Stich Abweichung, nach oben wie nach unten.'),
    ueberschrift('Sonderkarten'),
    p('Sonderkarten dürfen immer gespielt werden, auch wenn man bedienen könnte.'),
    ...abschnitt('Drache', 'Er ist stärker als jeder Zauberer und jede Zahlenkarte. Nur die Fee im selben Stich schlägt ihn.'),
    ...abschnitt('Fee', 'Liegt der Drache im selben Stich, gewinnt sie. Ohne ihn zählt sie wie ein Narr. Als aufgedeckte Karte bedeutet sie: kein Trumpf.'),
    ...abschnitt('Bombe', 'Der Stich wird weggeräumt und zählt für niemanden. Den nächsten eröffnet, wer ihn ohne die Bombe gewonnen hätte.'),
    ...abschnitt('Werwolf', 'Wer ihn auf der Hand hat, tauscht ihn vor den Ansagen gegen die aufgedeckte Karte und bestimmt dann den Trumpf: eine Farbe oder keinen. Das ersetzt die Wahl des Gebers. Alle wissen, welche Karte er genommen hat; der Werwolf selbst wird in dieser Runde nicht gespielt.'),
    ...abschnitt('Jongleur', 'Beim Ausspielen wählt man eine beliebige Farbe; in ihr zählt er 7½, also zwischen 7 und 8. Nach dem Stich gibt jeder gleichzeitig eine Handkarte seiner Wahl verdeckt nach links weiter, auch wenn die Bombe im Stich liegt. Nach dem letzten Stich einer Runde entfällt das.'),
    ...abschnitt('Wolke', 'Beim Ausspielen wählt man eine beliebige Farbe; in ihr zählt sie 9¾. Wer den Wolke-Stich gewinnt, muss seine Ansage um eins erhöhen oder senken. Unter 0 oder über die Zahl der Stiche geht es nicht, die Hausregel spielt dabei keine Rolle mehr. Liegt auch die Bombe im Stich, bleibt die Ansage unverändert.'),
    ...abschnitt('Gestaltwandler', 'Wer ihn legt, entscheidet in diesem Moment, ob er als Zauberer oder als Narr zählt.'),
    // Der Name des Spiels steht nur in Elementen mit data-zweck (Hinweis, Quelle); die Tests prüfen das.
    // Die Links sind nur Verweise: Beim Laden wird nichts von ihnen abgerufen.
    h('section', { 'data-zweck': 'quelle' },
      ...abschnitt('Quellen', QUELLEN.text),
      h('ul', { 'data-testid': 'quellen' }, ...QUELLEN.links.map((q) => h('li', {}, aussen(q.url, q.text))))),
  ];
}

function info(): HTMLElement[] {
  return [
    h('p', { 'data-testid': 'hinweistext', 'data-zweck': 'hinweis' }, HINWEIS),
    h('h3', {}, 'Wer dahintersteht'),
    p('Thomas Strauss, Kontakt über GitHub: DDxMI7'),
    p(h('a', { href: '/auswertung/', target: '_blank' }, 'Auswertung: Wie die KI gelernt hat')),
    p(aussen(QUELLCODE, 'Quellcode auf GitHub')),
    p('Lizenz: ', h('a', { href: '/LICENSE.txt', target: '_blank' }, 'Apache-2.0')),
    p(h('a', { href: '/THIRD-PARTY-NOTICES.txt', target: '_blank' }, 'Lizenzen der Fremdbestandteile')),
    p('Code mit Unterstützung von Claude Code geschrieben; Regeln, Design, Training und Auswertung von Thomas Strauss.'),
    h('h3', {}, 'Schrift'),
    p('Fira Sans, ', h('a', { href: '/schrift/OFL.txt', target: '_blank' }, 'SIL Open Font License 1.1')),
    p('Roboto Slab (Überschriften), ', h('a', { href: '/LICENSE.txt', target: '_blank' }, 'Apache License 2.0')),
  ];
}

function datenschutz(): HTMLElement[] {
  return [
    p('Diese Seite verwendet kein Tracking, keine Analyse und keine Cookies und lädt nichts von fremden Servern. Das Spiel läuft vollständig in deinem Browser.'),
    p('Spielerzahl, Stufe und Tempo werden lokal in deinem Browser gespeichert (localStorage), damit sie beim nächsten Besuch eingestellt sind. Sie werden nicht übertragen. Du kannst sie über die Einstellungen deines Browsers löschen.'),
    p('Eine angefangene Partie wird ebenfalls nur lokal in deinem Browser gespeichert, damit du sie nach dem Neuladen fortsetzen kannst, nirgends hin übertragen und nach dem Spielende gelöscht, sobald die letzte Rundentafel bestätigt ist.'),
    p('Die Seite wird von GitHub Pages ausgeliefert. GitHub verarbeitet dabei technisch bedingt Daten wie deine IP-Adresse. Näheres steht in der ',
      aussen(GITHUB_DATENSCHUTZ, 'Datenschutzerklärung von GitHub'), '.'),
  ];
}

export const SEITEN: Seite[] = [
  { id: 'regeln', titel: 'Regeln', inhalt: regeln },
  { id: 'info', titel: 'Info', inhalt: info },
  { id: 'datenschutz', titel: 'Datenschutz', inhalt: datenschutz },
];

// Als Dialog über dem aktuellen Bildschirm, damit eine laufende Partie erhalten bleibt.
// `ziel`: Anker eines Abschnitts (regelAnker), zu dem der Dialog gleich springt.
export function oeffneSeite(seite: Seite, ziel?: string): void {
  const dialog = h('dialog', { class: 'seite', 'aria-label': seite.titel, 'data-testid': 'seite' });
  dialog.append(
    h('div', { class: 'seitenkopf' }, h('h2', {}, seite.titel),
      h('button', { type: 'button', 'data-testid': 'schliessen', onclick: () => dialog.close() }, 'Schließen')),
    h('div', { class: 'text' }, ...seite.inhalt()));
  dialog.addEventListener('close', () => dialog.remove());
  document.body.append(dialog);
  dialog.showModal();
  dialog.scrollTop = 0;
  if (ziel) springe(ziel);
}

// Regeln öffnen, gleich beim Abschnitt mit diesem Titel.
export function oeffneRegeln(titel: string): void {
  oeffneSeite(SEITEN.find((s) => s.id === 'regeln')!, regelAnker(titel));
}
