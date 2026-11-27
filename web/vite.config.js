import { statSync } from 'node:fs';
import { defineConfig } from 'vite';

const CSP = "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'";

// Nur im Build: Der Entwicklungsserver braucht eingefügte Stile und eine WebSocket-Verbindung.
const csp = {
  name: 'csp',
  apply: 'build',
  transformIndexHtml: () => [{ tag: 'meta', attrs: { 'http-equiv': 'Content-Security-Policy', content: CSP }, injectTo: 'head-prepend' }],
};

const bytes = (f) => statSync(new URL(`../models/${f}`, import.meta.url)).size;

export default defineConfig({
  base: '/',
  plugins: [csp],
  // Fortschrittsanzeige: Content-Length zählt bei komprimierter Übertragung nicht die gelesenen Byte.
  define: { __MODELL_BYTES__: bytes('gen007.wznn') + bytes('wert006.wznn') },
  build: {
    assetsInlineLimit: 0,
    modulePreload: { polyfill: false },
  },
  server: { fs: { allow: ['..'] } },
});
