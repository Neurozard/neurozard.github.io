# Abweichungen vom Ausgangsstand

Die Engine ist ein Auszug aus einem größeren, nicht öffentlichen Stand. Hier steht, worin sie davon abweicht.

Zusätzlich gegenüber dem Hauptstand:

- Modelle lassen sich aus dem Speicher laden (`netmodel_from_mem`, `wertmodel_from_mem`, `bot_create_with`): Im Browser gibt es
  kein Dateisystem.
- `core/omp_shim.h` ersetzt OpenMP in Builds ohne Threads (WebAssembly).
- Browser-Schnittstelle `wasm/api.c` mit Web Worker.

Geändert:

- Die Karte mit der ID 52–55 heißt in der Anzeige „Zauberer“ (`card_name`); interne Bezeichner bleiben.
- Das erste Laden der Modelle lässt eine laufende Partie ohne Netz stehen (Lade-Fix, `api_load_models`).
- Die Bedenkzeit der Stufe „schwer“ ist an die Wartezeit der Oberfläche gekoppelt (`api_bot_step`, 500 bis 1500 ms).
- Fehlermeldungen und Kommentare nennen keine Werkzeuge, die es hier nicht gibt; `BOT_FOR_VERGLEICH` heißt der Einsatz im
  Bot-Vergleich.

Weggelassen:

- Programme und Module außerhalb von Regelkern, Bots, Netz-Inferenz, Merkmalen und Notation.
- Modelle unter einem Namen statt eines Pfads ansprechen (`modell=`).
- Funktionen ohne Aufrufer: Standardmodell setzen, Dateien auflisten, CRC-32, Farbvertauschung der Wertnetz-Merkmale und
  einige Hilfsfunktionen.

Die Entscheidungen der Bots sind dieselben: Mit den Modellen von `spezialist-v1` ergeben der Ausgangsstand und diese Engine
im nativen Build mit festen Flags dieselben Golden-Hashes (`tests/golden/spezialist-v1.sha256`).
