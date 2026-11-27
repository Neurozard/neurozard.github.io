import { fileURLToPath } from 'node:url';
import { defineConfig } from 'vite';
import { setzeEin } from './scripts/diagramme.mjs';

const pfad = (p) => fileURLToPath(new URL(p, import.meta.url));

// Die Diagramme der Auswertungsseite entstehen beim Bauen und stehen fertig im HTML.
const auswertung = {
  name: 'auswertung',
  transformIndexHtml: {
    order: 'pre',
    handler: (html, { filename }) => filename === pfad('auswertung/index.html') ? setzeEin(html, pfad('../analyse/daten')) : html,
  },
};

const CSP = "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; img-src 'self' data:";

// Nur im Build: Der Entwicklungsserver braucht eingefügte Stile und eine WebSocket-Verbindung.
const csp = {
  name: 'csp',
  apply: 'build',
  transformIndexHtml: () => [{ tag: 'meta', attrs: { 'http-equiv': 'Content-Security-Policy', content: CSP }, injectTo: 'head-prepend' }],
};

export default defineConfig({
  base: '/',
  appType: 'mpa',
  plugins: [auswertung, csp],
  build: {
    assetsInlineLimit: 0,
    modulePreload: { polyfill: false },
    rollupOptions: { input: { index: pfad('index.html'), auswertung: pfad('auswertung/index.html') } },
  },
  server: { fs: { allow: ['..'] } },
});
