# Abweichungen vom Ausgangsstand

Die Engine ist ein Auszug aus einem größeren, nicht öffentlichen Stand. Hier steht, worin sie davon abweicht.

Zusätzlich gegenüber dem Hauptstand:

- Modelle lassen sich aus dem Speicher laden (`netmodel_from_mem`, `wertmodel_from_mem`, `bot_create_with`): Im Browser gibt es
  kein Dateisystem.
- `core/omp_shim.h` ersetzt OpenMP in Builds ohne Threads (WebAssembly).
- Browser-Schnittstelle `wasm/api.c` mit Web Worker.
- Suche in Scheiben (`search_begin`, `search_step`, `search_hurry`, `search_end` in `bots/search.h`; `seatbot_begin`/`seatbot_end`;
  `api_bot_begin`/`api_bot_slice`): Der Worker nimmt zwischen zwei Scheiben Nachrichten an, „Weiter“ lässt die Suche mit den bis
  dahin gerechneten Welten entscheiden (mindestens `eile`, Standard 150 Welten). `search_decide` ist jetzt Beginn, eine Scheibe ohne
  Zeitgrenze und Ende; eine Scheibe endet nur zwischen zwei Bündeln. Mit fester Weltzahl sind die Entscheidungen deshalb bitgleich
  mit und ohne Scheiben (Golden-Hashes unverändert), beeilen wirkt dort nicht. Spielstärke mit Zeitbudget: siehe `wasm/PROTOKOLL.md`.

Geändert:

- Die Karte mit der ID 52–55 heißt in der Anzeige „Zauberer“ (`card_name`); interne Bezeichner bleiben.
- Das erste Laden der Modelle lässt eine laufende Partie ohne Netz stehen (Lade-Fix, `api_load_models`).
- Die Bedenkzeit der Stufe „schwer“ ist an die Wartezeit der Oberfläche gekoppelt (`api_bot_step`, 500 bis 1500 ms).
- Zufall der Bots in `wasm/api.c`: Statt eines Generators je Sitz, der einmal aus dem Seed gesetzt wird und über die ganze
  Partie läuft, bekommt jede Entscheidung einen frischen Generator aus Seed, Sitz und Zahl der bisherigen Aktionen
  (`bot_rng_seed`: SplitMix64 nacheinander über die drei Werte). So hängt zwischen zwei Entscheidungen kein Zustand, und ein
  Spielstand (`api_export`/`api_import`) geht nach dem Laden genauso weiter wie ohne Unterbrechung. Folge: Bei gleichem Seed
  spielt der Browser andere Züge als die private Engine (und als der Browser vor diesem Stand). Die Spielstärke ändert sich
  nicht messbar: 4 Spieler, Suche mit 100 Welten, Prior und Wertnetz auf allen Sitzen, 200 Seeds je zweimal (gerade Sitze alt
  und ungerade neu, dann vertauscht); Punktdifferenz neu − alt je Partie +0,1 im Mittel, 95-%-Intervall −9,1 bis +9,3. Regelkern, Bots und Golden-Hashes sind davon nicht berührt: Sie laufen nicht über `api.c`.
- Fehlermeldungen und Kommentare nennen keine Werkzeuge, die es hier nicht gibt; `BOT_FOR_VERGLEICH` heißt der Einsatz im
  Bot-Vergleich.

Weggelassen:

- Programme und Module außerhalb von Regelkern, Bots, Netz-Inferenz, Merkmalen und Notation.
- Modelle unter einem Namen statt eines Pfads ansprechen (`modell=`).
- Funktionen ohne Aufrufer: Standardmodell setzen, Dateien auflisten, CRC-32, Farbvertauschung der Wertnetz-Merkmale und
  einige Hilfsfunktionen.

Die Entscheidungen der Bots sind dieselben: Mit den Modellen von `spezialist-v1` ergeben der Ausgangsstand und diese Engine
im nativen Build mit festen Flags dieselben Golden-Hashes (`tests/golden/spezialist-v1.sha256`).
