# Neurozard

Ein Stichspiel mit Ansagen und Sonderkarten (Original siehe Hinweis unten; 25-Jahre-Edition mit Hausregel zur Ansagesumme)
gegen Computergegner, direkt im Browser: statisch ausgeliefert, ohne Server und ohne Datensammlung.

Spielen: <https://neurozard.github.io/> · Quellcode: <https://github.com/neurozard/neurozard.github.io>

| Pfad | Inhalt |
| --- | --- |
| `engine/` | Regelkern, Informationszustand, Bots (Heuristik, Netz, Suche mit Policy-Prior und Wertnetz), Netz-Inferenz; Regeln in `engine/RULES.md`, Abweichungen vom Ausgangsstand in `engine/ABWEICHUNGEN.md` |
| `models/` | Policy-Netz `gen007.wznn`, Wertnetz `wert006.wznn`, `SHA256SUMS`, Beschreibung in `MODELS.md` |
| `wasm/` | C-API `api.c`, Web Worker `worker.js`, Protokoll `PROTOKOLL.md`, Build- und Testskripte, Messseite `bench.html` |
| `web/` | Spieloberfläche (Vite, TypeScript, ohne Framework), Schriften Fira Sans und Roboto Slab, Browsertests |
| `analyse/` | Export der Trainings-Messdaten (`export.mjs`) und die bereinigten CSV-Dateien in `daten/` (Spalten in `daten/QUELLEN.md`) |
| `tests/` | Regel-, Szenario- und Engine-Tests (eigenes Mini-Framework `tests/test.h`) |

## Bauen und testen

### Nativ

C17, libc, libm, OpenMP.

```sh
make test            # alle Tests, Debug-Build mit AddressSanitizer und UBSan
make check           # voller Testumfang
make test-golden     # Golden-Hashes (feste Compiler-Flags, Modelle aus models/, x86-64 mit AVX2)
```

### WebAssembly

Emscripten in der Version aus `wasm/EMSDK_VERSION`.

```sh
source ~/emsdk/emsdk_env.sh
wasm/build.sh tests  # wasm/engine.{js,wasm}, wasm/simd/…, Testprogramme in build/wasm/
wasm/test.sh         # alle Tests unter Node, dazu eine Partie im Worker
make vergleich && wasm/vergleich.sh golden   # nativ gegen WebAssembly: Partien, Entscheidungen, Golden-Hashes
```

### Oberfläche

Node 22, nach `wasm/build.sh`. Der Build kopiert Engine, Worker und Modelle unter Namen mit Inhalts-Hash; sie liegen nicht
doppelt im Repo.

```sh
cd web && npm ci
npm run dev          # Entwicklungsserver
npm run build        # Typprüfung und dist/
npm run preview      # dist/ ausliefern
npx playwright install chromium && npm test    # Browsertests bei 360×800 und 412×915, Prüfung von dist/
npm run messen       # Größen, Ladezeiten, Bot-Züge „schwer“
npm run screenshots -- <Ordner>
```

Die Seite „Auswertung“ (`web/auswertung/`) bekommt ihre Diagramme beim Bauen aus `analyse/daten/` (`web/scripts/diagramme.mjs`);
sie kommt ohne JavaScript aus. Ihre Fußzeile führt über `/#info` und `/#datenschutz` zu den Dialogen des Spiels. Neue Messdaten: `node analyse/export.mjs <Pfad zum Trainings-Repo>`.

Schalter in der Adresse für Tests und Fehlersuche: `?seed=12` (feste Partie), `?pause=0` (Anzeigedauer der Ereignisse in ms),
`?simd=0` (Build ohne SIMD).

Messen der Engine im Browser: `python3 -m http.server 8000` im Wurzelordner, dann `http://localhost:8000/wasm/bench.html`.

Ein Push auf `main` baut, testet und veröffentlicht die Seite (`.github/workflows/pages.yml`).

## Hinweis

Dieses Programm ist ein inoffizielles, nicht kommerzielles Fanprojekt. Es basiert auf dem Kartenspiel Wizard von Ken Fisher.
Rechteinhaber von Wizard ist die AMIGO Spiel + Freizeit GmbH, Dietzenbach. Kartenbezeichnungen und Regeln werden mit
freundlicher Genehmigung von AMIGO verwendet. Alle Grafiken sind eigene Gestaltung. (Wortlaut in `HINWEIS.md`.)

Code mit Unterstützung von Claude Code geschrieben; Regeln, Design, Training und Auswertung von Thomas Strauss.

## Lizenz

Code und Modelle stehen unter der Apache-Lizenz 2.0 (`LICENSE`, `NOTICE`). Die Schrift Roboto Slab (Teilmenge) steht unter der Apache-Lizenz 2.0. Die Schrift Fira Sans steht unter der SIL Open
Font License 1.1 (`web/public/schrift/OFL.txt`). Lizenztexte aller ausgelieferten Fremdbestandteile: `THIRD-PARTY-NOTICES`.

## Rechte am Spiel

Die Lizenz gilt für Code und Modelle. Name, Regeln und Kartenbezeichnungen von Wizard gehören der AMIGO Spiel + Freizeit
GmbH; ihre Genehmigung gilt nur für dieses Projekt. Wer es weiterverwendet, braucht eine eigene Genehmigung von AMIGO.
