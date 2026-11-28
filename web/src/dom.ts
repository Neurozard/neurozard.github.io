type Kind = Node | string | null | undefined | false;

interface Eigenschaften {
  class?: string;
  onclick?: (e: MouseEvent) => void;
  disabled?: boolean;
  [attribut: string]: unknown;
}

export function h<K extends keyof HTMLElementTagNameMap>(tag: K, eig: Eigenschaften = {}, ...kinder: Kind[]): HTMLElementTagNameMap[K] {
  const el = document.createElement(tag);
  for (const [name, wert] of Object.entries(eig)) {
    if (wert === undefined || wert === null || wert === false) continue;
    if (name === 'onclick') el.addEventListener('click', wert as EventListener);
    else el.setAttribute(name, wert === true ? '' : String(wert));
  }
  for (const k of kinder) if (k !== null && k !== undefined && k !== false) el.append(k);
  return el;
}

// Ersetzt den Inhalt und hält den Tastaturfokus auf dem Element mit demselben data-fokus.
export function ersetze(ziel: HTMLElement, ...kinder: Kind[]): void {
  const aktiv = document.activeElement;
  const marke = aktiv instanceof HTMLElement && ziel.contains(aktiv) ? aktiv.dataset.fokus : undefined;
  ziel.replaceChildren(...kinder.filter((k): k is Node | string => k !== null && k !== undefined && k !== false));
  if (marke) ziel.querySelector<HTMLElement>(`[data-fokus="${marke}"]`)?.focus({ preventScroll: true });
}
