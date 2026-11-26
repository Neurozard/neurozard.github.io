// Prüft den fertigen Build (web/dist): Wortmarke, Bilddateien, externe Adressen.
import { readdirSync, readFileSync } from 'node:fs';
import { join, relative } from 'node:path';
import { fileURLToPath } from 'node:url';
import { expect, test } from '@playwright/test';

const dist = fileURLToPath(new URL('../dist', import.meta.url));
const hinweis = readFileSync(new URL('../../HINWEIS.md', import.meta.url), 'utf-8').replace(/^#.*$/m, '').trim();
const dateien = () => readdirSync(dist, { recursive: true, withFileTypes: true })
  .filter((e) => e.isFile())
  .map((e) => join(e.parentPath, e.name))
  .map((pfad) => ({ name: relative(dist, pfad), inhalt: readFileSync(pfad) }));

test('„Wizard“ steht nur im Hinweistext', () => {
  let mitHinweis = 0;
  for (const { name, inhalt } of dateien()) {
    let text = inhalt.toString('utf-8');
    if (text.includes(hinweis)) {
      mitHinweis++;
      text = text.replace(hinweis, '');
    }
    expect(text.includes('Wizard'), name).toBe(false);
  }
  expect(mitHinweis).toBe(1);
});

test('keine Bilddateien', () => {
  const erlaubt = /\.(html|css|js|wasm|wznn|woff2)$|^models\/SHA256SUMS$|^schrift\/OFL\.txt$/;
  for (const { name, inhalt } of dateien()) {
    expect(name).toMatch(erlaubt);
    expect(inhalt.toString('latin1'), name).not.toMatch(/data:image|<svg|^(\x89PNG|GIF8|\xff\xd8\xff)/);
  }
});

test('externe Adressen sind nur die Links auf Info und Datenschutz', () => {
  const gefunden = new Set();
  for (const { name, inhalt } of dateien()) {
    // Der Lizenztext der Schrift nennt Adressen, ruft aber nichts auf.
    if (name === 'schrift/OFL.txt') continue;
    for (const m of inhalt.toString('latin1').matchAll(/(?:https?|wss?):\/\/[^\s"'`<>()\\]+/g)) gefunden.add(m[0]);
  }
  expect([...gefunden].sort()).toEqual([
    'https://docs.github.com/de/site-policy/privacy-policies/github-general-privacy-statement',
    'https://github.com/DDxMI7/neurozard',
  ]);
});
