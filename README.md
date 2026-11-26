# Neurozard

Engine für ein Stichspiel mit Sonderkarten (Original siehe Hinweis unten; 25-Jahre-Edition mit Hausregel zur Ansagesumme), gebaut
für den Browser: Solo gegen Bots, statisch auslieferbar, ohne Server und ohne Datensammlung. Dieser Stand enthält die Engine in C,
den WebAssembly-Build mit einer JSON-Schnittstelle für einen Web Worker und die trainierten Netze. Die Oberfläche folgt.

Inhalt:

| Pfad | Inhalt |
| --- | --- |
| `engine/` | Regelkern, Informationszustand, Bots (Heuristik, Netz, PIMC-Suche mit Policy-Prior und Wertnetz), Netz-Inferenz; Regeln in `engine/RULES.md` |
| `models/` | Policy-Netz `gen004.wznn`, Wertnetz `wert006.wznn`, `SHA256SUMS`, Beschreibung in `MODELS.md` |
| `wasm/` | C-API `api.c`, Web Worker `worker.js`, Protokoll `PROTOKOLL.md`, Build- und Testskripte, Messseite `bench.html` |
| `tests/` | Regel-, Szenario- und Engine-Tests (eigenes Mini-Framework `tests/test.h`) |

## Bauen und testen

Nativ (C17, libc, libm, OpenMP):

```sh
make test            # alle Tests, Debug-Build mit AddressSanitizer und UBSan
make check           # voller Testumfang
make test-golden     # Golden-Hashes (Messung-Build, Modelle aus models/)
```

WebAssembly (Emscripten, Version in `wasm/EMSDK_VERSION`):

```sh
source ~/emsdk/emsdk_env.sh
wasm/build.sh tests  # wasm/engine.{js,wasm}, wasm/simd/…, Testprogramme in build/wasm/
wasm/test.sh         # alle Tests unter Node, dazu eine Partie im Worker
make vergleich && wasm/vergleich.sh golden   # nativ gegen WebAssembly: Partien, Entscheidungen, Golden-Hashes
```

Messen im Browser: `python3 -m http.server 8000` im Wurzelordner, dann `http://localhost:8000/wasm/bench.html`.

## Hinweis

Dieses Programm ist ein inoffizielles, nicht kommerzielles Fanprojekt. Es basiert auf dem Kartenspiel Wizard von Ken Fisher.
Rechteinhaber von Wizard ist die AMIGO Spiel + Freizeit GmbH, Dietzenbach. Kartenbezeichnungen und Regeln werden mit
freundlicher Genehmigung von AMIGO verwendet. Alle Grafiken sind eigene Gestaltung. (Wortlaut in `HINWEIS.md`.)

Code mit Unterstützung von Claude Code geschrieben; Regeln, Design, Training und Auswertung von Thomas Strauss.

Lizenz: MIT (`LICENSE`).
