import { defineConfig } from '@playwright/test';

const telefon = (width, height) => ({ viewport: { width, height }, hasTouch: true, isMobile: true });

export default defineConfig({
  testDir: 'tests',
  outputDir: 'test-results',
  fullyParallel: true,
  // Die Stufe „schwer“ rechnet mit Zeitbudget auf allen Kernen eines Workers.
  workers: 2,
  timeout: 300_000,
  reporter: 'list',
  use: { baseURL: 'http://localhost:4173' },
  projects: [
    { name: '360x800', use: telefon(360, 800), testIgnore: /(dist|gestaltung)\.spec/ },
    { name: '412x915', use: telefon(412, 915), testIgnore: /(dist|gestaltung)\.spec/ },
    // Setzt seine Fenstergrößen selbst.
    { name: 'formate', use: telefon(360, 800), testMatch: /gestaltung\.spec/ },
    { name: 'dist', testMatch: /dist\.spec/ },
  ],
  webServer: {
    command: 'npm run build && npm run preview -- --port 4173 --strictPort',
    url: 'http://localhost:4173',
    reuseExistingServer: false,
    timeout: 120_000,
  },
});
