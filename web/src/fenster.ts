// Kleine Fenster über dem Spiel: Menü, Kartenregel, letzter Stich, Rückfrage. Ein offenes Fenster hält die Bots an.
import { h } from './dom';

export function oeffneFenster(
  titel: string,
  testid: string,
  inhalt: (schliesse: () => void) => HTMLElement[],
  knopf: string | null = 'Schließen',
): HTMLDialogElement {
  const fenster = h('dialog', { class: 'fenster', 'aria-label': titel, 'data-testid': testid });
  const zu = () => fenster.close();
  fenster.append(
    h('h2', {}, titel),
    ...inhalt(zu),
    ...(knopf ? [h('button', { type: 'button', 'data-testid': 'zu', onclick: zu }, knopf)] : []));
  // Ein Tipp neben das Fenster schließt es; der Klick trifft dann den Dialog selbst, außerhalb seines Rechtecks.
  fenster.addEventListener('click', (e) => {
    const r = fenster.getBoundingClientRect();
    if (e.target === fenster && (e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom)) zu();
  });
  fenster.addEventListener('close', () => fenster.remove());
  document.body.append(fenster);
  fenster.showModal();
  return fenster;
}

// Eigene Rückfrage statt des Browserdialogs; Schließen auf anderem Weg zählt als Nein.
export function rueckfrage({ titel, text, ja, nein }: { titel: string; text: string; ja: string; nein: string }): Promise<boolean> {
  return new Promise((fertig) => {
    let antwort = false;
    const fenster = oeffneFenster(titel, 'rueckfrage', (zu) => [
      h('p', {}, text),
      h('div', { class: 'knopfzeile' },
        h('button', { type: 'button', 'data-testid': 'nein', onclick: zu }, nein),
        h('button', {
          type: 'button', class: 'haupt', 'data-testid': 'ja',
          onclick: () => {
            antwort = true;
            zu();
          },
        }, ja)),
    ], null);
    fenster.addEventListener('close', () => fertig(antwort));
  });
}

export function schliesseAlle(): void {
  for (const d of document.querySelectorAll('dialog')) d.close();
}
