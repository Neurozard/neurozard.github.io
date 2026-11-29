# Protokoll der Engine im Browser (Version 1)

Die Oberfläche spricht nur mit dem Web Worker `wasm/worker.js`; der Worker ruft die C-API (`wasm/api.h`). Regeln kennt nur die
Engine: Was legal ist, was gesperrt ist und wie eine Aktion heißt, steht in den Antworten.

```js
const engine = new Worker(new URL('wasm/worker.js', import.meta.url), { type: 'module' });   // mit SIMD: 'wasm/worker.js?simd'
engine.postMessage({ id: 1, typ: 'init' });
engine.onmessage = (e) => { const { id, antwort } = e.data; /* … */ };
```

Jede Nachricht hat eine frei gewählte `id`; die Antwort kommt als `{id, antwort}` zurück. Während `init` lädt, beantwortet der
Worker weitere Nachrichten; Aufrufe der Engine selbst laufen nacheinander. Die Suche eines `botStep` rechnet in Scheiben zu 25 ms;
dazwischen nimmt der Worker Nachrichten an. `beeilen` beantwortet er sofort. Jede andere Nachricht, die während der Suche kommt,
wartet, bis der Zug fertig ist, und beschleunigt ihn wie `beeilen`.

Jede `antwort` enthält `protokoll` (diese Version: 1) und `ok`. Bei `ok: false` steht der Grund in
`fehler: {code, text}`; `text` ist deutsch und kann angezeigt werden.

| Code | Bedeutung |
| --- | --- |
| `pruefsumme` | Modelldatei fehlt in `models/SHA256SUMS` oder ihr SHA-256 passt nicht |
| `modell` | Modelldatei unlesbar oder falscher Typ; Stufe mit Netz ohne geladene Modelle |
| `laden` | eine Modelldatei oder `SHA256SUMS` ließ sich nicht holen (Netz, HTTP-Status) |
| `konfiguration` | `newGame`: Konfiguration ungültig |
| `regeln` | `newGame`, `import`: Preset unbekannt, Varianten oder Sonderkarten-Auswahl (gibt es in Version 1 noch nicht) |
| `stufe` | `newGame`: Stufe bzw. Bot-Angabe unbekannt |
| `keine_partie` | noch kein `newGame` |
| `nicht_am_zug`, `mensch_am_zug` | `apply` bzw. `botStep` zur falschen Zeit |
| `illegale_aktion` | `apply` mit einer Aktion, die nicht in `legal` steht; `import`: Aktion an ihrer Stelle nicht erlaubt |
| `spiel_vorbei` | Partie beendet |
| `bereich` | `events` mit einer Nummer außerhalb der Liste |
| `spielstand` | `import`: kein vollständiges JSON-Objekt (abgeschnitten), Feld fehlt, Aktion keine Zahl von 0 bis 168 |
| `format` | `import`: unbekanntes Format des Spielstands |
| `suche_laeuft`, `keine_suche` | nur C-API: `api_bot_begin` bzw. `api_bot_step` während einer laufenden Suche, `api_bot_slice` ohne Suche (der Worker vermeidet beides) |
| `keine_engine`, `nachricht`, `intern`, `speicher` | Programmfehler oder kein Speicher |

## Nachrichten

### `engine` (P-09)

`{typ: 'engine'}`

Lädt nur die Engine; danach gehen Partien ohne Netz (leicht). Antwort: `dauerMs`.

Liegen die Dateien unter Namen mit Inhalts-Hash (so liefert `web/` sie aus), nennt `dateien` sie, bei `engine` und `init`:

```js
dateien: {
  engine: {js: '/wasm/simd/engine-<hash>.js', wasm: '/wasm/simd/engine-<hash>.wasm'},
  policy: {url: '/models/gen007-<hash>.wznn', sha256: '<64 Hexziffern>'},
  wert: {url: '/models/wert006-<hash>.wznn', sha256: '…'},
}
```

Ohne `dateien` gelten die Namen aus `wasm/build.sh` und `models/` (Tests unter Node, `wasm/bench.html`).

### `init` (P-08, P-09)

`{typ: 'init', dateien?, modelle?: '../models/', policy?: 'gen007.wznn', wert?: 'wert006.wznn', fortschritt?: true}`

Lädt die Engine, holt beide Modelle per `fetch` (relativ zum Worker) und prüft ihre SHA-256-Summen gegen `dateien` bzw.
gegen `SHA256SUMS` neben den Modellen
(`crypto.subtle`; ohne sicheren Kontext, z. B. `http://` im WLAN, rechnet die Engine selbst) und übergibt die Modelle der Engine.
Antwort: `policy: {generation, architektur}`, `wert: {…}`, `zeiten: {engineMs, ladenMs, hashMs, parsenMs, gesamtMs}`.

Mit `fortschritt: true` kommen vor der Antwort Zwischenmeldungen `{id, fortschritt: {geladen}}` (Byte beider Modelle, bisher
gelesen). Das erste Laden lässt eine laufende Partie ohne Netz stehen; erneutes Laden beendet die Partie.

### `newGame` (P-01, P-02, P-05)

```js
{typ: 'newGame', config: {
  spieler: 4,                    // 3–6
  mensch: 0,                     // Sitz des Menschen, 0 … spieler−1 (Standard 0)
  stufen: ['leicht', 'mittel', 'schwer'],   // je Bot in Sitzreihenfolge ohne den Menschen, oder ein Text für alle (Standard 'leicht')
  seed: '123456789',             // Zahl bis 2^53 oder Text mit bis zu 20 Ziffern (64 Bit)
  regeln: {preset: '25-jahre-hausregel', varianten: [], sonderkarten: ['drache', 'fee', 'bombe', 'werwolf', 'jongleur', 'wolke', 'gestaltwandler']},
}}
```

`regeln` darf fehlen (dann das Preset `25-jahre-hausregel`). Version 1 kennt nur dieses Preset; `varianten` muss leer sein,
`sonderkarten` (falls angegeben) alle sieben enthalten. Alles andere wird mit Code `regeln` abgelehnt.

Stufen:

| Stufe | Bot | Modelle |
| --- | --- | --- |
| `leicht` | `heuristik` (regelbasiert) | – |
| `mittel` | `netz` (beste Aktion des Policy-Netzes) | gen007 |
| `schwer` | `such:zeit=500ms` (Suche mit Policy-Prior und Wertnetz; Zeitbudget je `botStep`, siehe dort) | gen007, wert006 |

Statt einer Stufe geht jede Bot-Angabe (`engine/bots/bot.h`), z. B. `such:samples=200` (feste Weltenzahl, deterministisch)
oder `zufall`.

Gleicher Seed, gleiche Stufen und gleiche Züge ergeben dieselbe Partie: gleiche Verteilung, gleicher erster Geber, gleiche
Bot-Züge (außer bei Zeitbudget, dort hängt die Zahl der Welten von der Rechengeschwindigkeit ab).

Antwort: `amZug`, `menschAmZug`. Danach ist entweder der Mensch dran oder ein Bot (`botStep`).

### `state` (P-03)

Sicht des Menschen, nie die Karten anderer Spieler:

| Feld | Inhalt |
| --- | --- |
| `spieler`, `mensch`, `runde`, `runden`, `geber` | Sitze 0-basiert |
| `phase` | `trumpfwahl`, `werwolf`, `ansage`, `spiel`, `weitergabe`, `wolke`, `spielende` |
| `amZug`, `menschAmZug`, `spielende` | wer entscheidet (−1 nach dem Ende) |
| `regeln` | `{preset, hausregel, varianten, sonderkarten}` |
| `teilnehmer` | je Sitz `{sitz, mensch}`, bei Bots zusätzlich `stufe` und `bot` (Anzeigename) |
| `punkte` | Gesamtpunkte aus abgeschlossenen Runden |
| `trumpfkarte` | aufgedeckte Karte oder `null` |
| `trumpf` | `blau`, `rot`, `gruen`, `gelb`, `kein`; `null`, solange er gewählt wird |
| `werwolf` | Sitz des Werwolf-Besitzers (hat die Trumpfkarte genommen) oder `null` |
| `hand` | eigene Karten, nach ID sortiert |
| `weitergabe` | eigene gewählte Karte während der Jongleur-Weitergabe, sonst `null` |
| `ansagen`, `stiche`, `rundenstand` | je Sitz; Ansage `null` = noch offen, nach einer Wolke die geänderte; `rundenstand` = Punkte, wenn die Runde jetzt endete |
| `wolke` | Wolke-Änderung dieser Runde `{spieler, von, auf}` (Ansage vorher und nachher) oder `null`; je Runde höchstens eine |
| `stich` | `{eroeffner, farbe, frei, karten: [{spieler, karte}]}` (laufender Stich) |
| `letzterStich` | `{eroeffner, gewinner, bombe, karten}` oder `null` |
| `sieger` | nur nach dem Ende |

Karte: `{id, code, name}` mit `id` 0–66 (`engine/RULES.md` R-02), `code` in Kurznotation (`y10`, `W`, `JO:r`), `name` deutsch
(„Gelb 10“, „Zauberer“). Gespielte Jongleur/Wolke haben `farbe`, ein gespielter Gestaltwandler `als: 'wizard' | 'narr'`.

### `legal` (P-04)

`aktionen`: alle legalen Aktionen des Menschen (leer, wenn er nicht dran ist), je `{id, typ, text, …}`. Die vier Zauberer und die
vier Narren sind gleichwertig; eine Aktion nennt nur eines der Exemplare. Karten mit gleichem `name` gehören zur selben Aktion.

| `typ` | Zusatzfelder | Beispiel `text` |
| --- | --- | --- |
| `karte` | `karte` (mit `farbe` bzw. `als` bei Jongleur, Wolke, Gestaltwandler: je Farbe/Seite eine eigene Aktion) | „Gelb 10 spielen“, „Jongleur als Rot spielen“ |
| `ansage` | `wert` | „2 Stiche ansagen“ |
| `trumpf` | `trumpf` (Geber nach aufgedecktem Zauberer/Sonderkarte) | „Trumpf Grün“ |
| `werwolf` | `trumpf` (auch `kein`) | „Kein Trumpf“ |
| `weitergabe` | `karte` | „Blau 3 weitergeben“ |
| `wolke` | `delta` (+1/−1) | „Ansage erhöhen auf 3“ |

`gesperrt`: Ansagen, die die Hausregel verbietet, mit Grund: `[{typ: 'ansage', wert: 2, grund: 'Hausregel: …'}]`.

### `apply` (P-06)

`{typ: 'apply', aktion: <id aus legal>}`. Antwort wie `botStep`.

### `botStep` (P-06)

`{typ: 'botStep', zeitMs?: 850}`

Ein Zug des Bots, der dran ist. `zeitMs` ist die Bedenkzeit der Stufe `schwer` für diese Entscheidung: Die Engine begrenzt sie
auf 500 bis 1500 ms; ohne Angabe gelten 500 ms. Andere Bots übergehen den Wert, ebenso Entscheidungen ohne Wahl. Die Suche
endet früher, wenn sie 100.000 Welten durchgerechnet hat (in den ersten Runden).

Die Oberfläche übergibt die Zeit, die die Anzeige ohnehin noch steht (`web/src/tisch.ts`): nach einem Zug im gewählten Tempo
also dessen Anzeigedauer (langsam 1500, normal 850, schnell 350 ms, damit 500 ms), nach einem Stich bis zu 1500 ms. Die
Wartezeit je Bot-Zug wird dadurch nicht länger als bei fester Bedenkzeit von 500 ms.

Die Suche rechnet in Scheiben (`api_bot_begin`, dann `api_bot_slice` mit 25 ms, bis der Zug feststeht). Eine Scheibe endet nur
zwischen zwei Bündeln von Welten (8 Welten, unter 1 ms); zwischen zwei Scheiben gibt der Worker die Ereignisschleife frei. Wählt
der Mensch während der Suche „Weiter“, schickt die Oberfläche `beeilen`: Die Suche entscheidet dann mit den bis dahin gerechneten
Welten, mindestens aber mit 150 (siehe unten). Bedenkzeit und Tempo hängen weiter wie oben zusammen.

Antwort: `amZug`, `menschAmZug`, `spielende`, `ereignisse` (neu seit dem Aufruf), `dauerMs`; dazu `scheiben` (Zahl der Scheiben,
0 ohne Suche) und nach `beeilen` `nachBeeilenMs` (Zeit vom Eintreffen von `beeilen` bis zum fertigen Zug).

### `beeilen`

`{typ: 'beeilen'}`

Läuft gerade die Suche eines `botStep`, endet sie, sobald die Untergrenze erreicht ist; der `botStep` antwortet dann wie sonst.
Die Antwort auf `beeilen` kommt sofort: `rechnet` (lief eine Suche). Ohne laufende Suche geschieht nichts. Mit fester Weltzahl
(z. B. `such:samples=200`) wirkt `beeilen` nicht: Solche Partien bleiben reproduzierbar.

Untergrenze 150 Welten (`such:eile=150`, Standard): gemessen mit `vergleich eile` (`wasm/vergleich.c`) an 200 Entscheidungen
(3–6 Spieler, alle Rundengrößen), „beeilen“ gleich nach dem Start gegen die volle Suche mit 500 ms:

| Welten | gleiche Wahl | Verlust (Punkte je Entscheidung) | WASM+SIMD nach dem Beeilen: Median / p95 / max |
| ---: | ---: | ---: | --- |
| 24 | 73,5 % | 0,48 | 1,5 / 6,0 / 9,8 ms |
| 50 | 79,0 % | 0,28 | 2,8 / 13,4 / 22,2 ms |
| 100 | 84,0 % | 0,19 | 4,6 / 23,9 / 40,7 ms |
| **150** | **90,0 %** | **0,08** | **6,1 / 33,5 / 58,2 ms** |
| 200 | 90,0 % | 0,07 | 7,5 / 40,7 / 79,7 ms |
| 400 | 92,5 % | 0,03 | 13,0 / 70,1 / 155,2 ms |

Der Verlust ist der Abstand der gewählten Aktion zur besten nach den Mittelwerten der vollen Suche (überschätzt ihn eher, weil die
volle Suche ihre beste Aktion auch nach Zufall auswählt). Bis 150 Welten sinkt er deutlich, danach kaum noch; die Rechenzeit
wächst dagegen weiter. Mit 150 Welten bleibt der ungünstigste Fall samt einer laufenden Scheibe unter 150 ms. Meist ist die
Untergrenze beim Druck auf „Weiter“ längst erreicht (der Worker rechnet dann keine Welt mehr).

Gemessen im Browser (`web/tests/weiter.spec.mjs`, Chromium headless, 360 × 800, Stufe schwer, Klick 100 ms nach dem Start der
Suche, je 50 Messungen): vom Klick bis zur Anzeige des Bot-Zugs (erstes Bild nach der Änderung) Tempo langsam Median 31,3 ms,
p95 31,9 ms; Tempo normal Median 31,4 ms, p95 32,0 ms. Im Worker nach dem Eintreffen von `beeilen` Median 0,1 ms. Ungünstigster
Fall, Klick im selben Moment, in dem der `botStep` an den Worker geht (`beeilen` kommt vor der ersten Scheibe an, die Untergrenze
wird erst noch gerechnet), Tempo normal: Median 13,1 ms, p95 21,9 ms; im Worker Median 1,8 ms, p95 9,2 ms.

Spielstärke (`vergleich staerke`, nativ, 4 Spieler, Stufe schwer mit 100 ms und 1 Thread auf allen Sitzen; 200 Seeds je zweimal,
erst die geraden, dann die ungeraden Sitze mit der neuen Variante; Punktdifferenz neu − alt je Partie, 95-%-Intervall über die
Seeds):

| Vergleich | Partien | Differenz | 95 % |
| --- | ---: | ---: | --- |
| in Scheiben zu 25 ms gegen am Stück | 400 | −3,3 | −10,0 bis +3,3 |
| in Scheiben, bei jedem Zug sofort beeilt (150 Welten) gegen am Stück | 400 | −7,8 | −15,3 bis −0,2 |

Scheiben allein kosten keine messbare Stärke. Wer bei jedem Zug sofort „Weiter“ wählt, schwächt den Bot leicht (etwa 0,5 Punkte
je Runde bei 15 Runden); das ist der Preis der kürzeren Bedenkzeit.
Rundenwechsel geschehen automatisch: Nach dem letzten Stich folgen `rundenende` und `rundenstart` (bzw. `spielende`).

### `events` (P-07)

`{typ: 'events', n}`: alle Ereignisse ab Nummer `n` (`anzahl` = Gesamtzahl). Jedes Ereignis hat `n` und `typ`:

| `typ` | Felder |
| --- | --- |
| `rundenstart` | `runde`, `geber`, `trumpfkarte`, `trumpf` (`null` = wird gewählt), `werwolf` |
| `trumpf`, `werwolf` | `spieler`, `trumpf` |
| `ansage` | `spieler`, `wert` |
| `karte` | `spieler`, `karte` |
| `stich` | `eroeffner`, `gewinner` (bei Bombe: wer ohne Bombe gewonnen hätte und als Nächstes eröffnet), `bombe`, `karten` |
| `weitergabe` | `spieler`, `karte` (nur bei der eigenen Weitergabe, sonst `null`) |
| `tausch` | `gegeben`, `erhalten` (eigene Karten nach der Jongleur-Weitergabe) |
| `wolke` | `spieler`, `delta`, `von` (Ansage vorher), `ansage` (neu) |
| `rundenende` | `runde`, `ansagen` (die gewerteten, nach einer Wolke die geänderte), `stiche`, `punkte` (der Runde), `gesamt`, `wolke` (wie in `state`) |
| `spielende` | `gesamt`, `sieger` |

### `export`, `import` (P-11)

`{typ: 'export'}` liefert den Spielstand der laufenden Partie unter `stand`, daneben für die Anzeige `runde`, `runden`, `spieler`
und `spielende`:

```js
stand: {
  format: 1,
  preset: '25-jahre-hausregel',
  config: {spieler: 3, mensch: 0, stufen: ['mittel', 'mittel']},   // je Bot in Sitzreihenfolge ohne den Menschen
  seed: '123456789',                                               // immer als Text
  aktionen: [150, 149, 37, 12, …],                                 // jede ausgeführte Aktion (Mensch und Bots), Index 0–168
}
```

`{typ: 'import', stand}` (Objekt oder JSON-Text) baut die Partie neu auf: Seed und Konfiguration wie bei `newGame`, dann jede
Aktion der Reihe nach, jeweils erst auf Legalität geprüft. Bot-Aktionen werden aus der Liste übernommen, nicht neu berechnet (die
Suche mit Zeitbudget ist nicht reproduzierbar). Danach steht die Partie genau dort, wo exportiert wurde, auch mitten im Stich, vor
einer Sonderkarten-Entscheidung oder während ein Bot am Zug ist (dann weiter mit `botStep`); `events` liefert alle Ereignisse ab
Partiebeginn. Antwort: `amZug`, `menschAmZug`, `spielende`, `runde`, `aktionen` (Anzahl).

Die Modelle stehen nicht im Spielstand: Er bleibt nach einem Modell-Update gültig, solange Format und Preset passen. Stufen mit
Netz brauchen beim Import wie bei `newGame` geladene Modelle (sonst `modell`).

Fehler (`spielstand`, `format`, `regeln`, `illegale_aktion` mit Nummer der Aktion, dazu die Codes von `newGame`) lassen die
vorige Partie unverändert; es gibt keinen halben Zustand. Größe am Ende der längsten Partie (3 Spieler, 20 Runden): etwa
2,4 KB bei rund 750 Aktionen.

Damit eine importierte Partie genauso weitergeht wie ohne Unterbrechung, ziehen Bots ihren Zufall je Entscheidung neu aus Seed,
Sitz und Zahl der bisherigen Aktionen; zwischen zwei Entscheidungen hält die Engine keinen Zufallszustand.

## Stufe „schwer“

Suche mit Policy-Prior `gen007` (k = 4, Masse 0,9) und Wertnetz `wert006` (ein Stich Heuristik, dann Wertnetz; nur im
Kartenspiel, Ansage und Trumpfwahl per Rollout), in Scheiben zu 25 ms; nach `beeilen` mindestens 150 Welten. `bot_create_with` (`engine/bots/bot.c`) gibt Solo-Bots beide Modelle; der
Anzeigename „Such 500ms +Wert(S) +Prior“ in `state.teilnehmer` nennt das Mindestbudget, `tests/test_api.c` prüft ihn.

## Tests

`tests/test_api.c` (nativ und als WebAssembly unter Node): P-10 Bedenkzeit, P-01 Konfiguration, P-02 Presets, P-03 keine verdeckten Karten in
`state` (gegen die Wahrheit geprüft, nach jedem Schritt ganzer Partien), P-04 legale Aktionen und gesperrte Ansage, P-05 Stufen mit
Netz brauchen Modelle, P-06 komplette Partien, gleiche Partie bei gleichem Seed, P-07 Ereignisliste, P-08 SHA-256, P-11 Spielstand:
500 Partien (3–6 Spieler, feste Seeds, Bots mit fester Weltenzahl) an zufälliger Stelle exportiert und importiert, Zustands-Prüfsumme
(`api_zustand_pruefsumme`, nur für Tests) vorher gleich nachher und gleicher Endzustand wie ohne Unterbrechung (`make test` 16
Partien, `make check` und `wasm/test.sh` 500); manipulierte Stände (illegale Aktion, falsches Preset und Format, jeder abgeschnittene
Anfang) werden abgelehnt, ohne die laufende Partie zu ändern.
Ansagen, Stiche und Punkte in `state` gegen die Ereignisse und die Rundenabrechnung: 200 Partien (`make test` 80; 3–6 Spieler, feste Seeds), nach
jedem Schritt; Punkte unabhängig nach der Regel nachgerechnet.
P-12 Suche in Scheiben: Partien mit fester Weltzahl, Prior und Wertnetz (Testmodelle) dreimal, mit `api_bot_step`, in Scheiben zu
1 ms und in Scheiben mit `beeilen`: dieselbe Zustands-Prüfsumme; `beeilen` mit Zeitbudget beendet die Suche früh; Fehlercodes;
`api_new_game` verwirft eine laufende Suche. `tests/test_search.c` S-20: dieselbe Suche am Stück und in kürzesten Scheiben
bitgleich (alle Felder außer den Zeiten) über 2000 Entscheidungen aller Arten (`make check`, `wasm/test.sh`; 60 in `make test`),
mit fester Weltzahl und mit nie ablaufendem Zeitbudget; beeilen mit Zeitbudget gleich einer Suche mit der Untergrenze als
Höchstzahl.
`web/tests/weiter.spec.mjs`: „Weiter“ während der Suche, Tempo langsam und normal (Klick nach 100 ms) und Klick sofort beim Start
der Suche, je 50 Messungen vom Klick bis zur Anzeige.
`wasm/test_worker.mjs`: P-09 Worker unter Node (Prüfsumme, unbekanntes Preset, komplette Partie gegen fünf Bots, Spielstand
über `export`/`import`).
