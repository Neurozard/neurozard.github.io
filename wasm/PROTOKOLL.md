# Protokoll der Engine im Browser (Version 1)

Die Oberfläche spricht nur mit dem Web Worker `wasm/worker.js`; der Worker ruft die C-API (`wasm/api.h`). Regeln kennt nur die
Engine: Was legal ist, was gesperrt ist und wie eine Aktion heißt, steht in den Antworten.

```js
const engine = new Worker(new URL('wasm/worker.js', import.meta.url), { type: 'module' });   // mit SIMD: 'wasm/worker.js?simd'
engine.postMessage({ id: 1, typ: 'init' });
engine.onmessage = (e) => { const { id, antwort } = e.data; /* … */ };
```

Jede Nachricht hat eine frei gewählte `id`; die Antwort kommt als `{id, antwort}` zurück. Während `init` lädt, beantwortet der
Worker weitere Nachrichten; Aufrufe der Engine selbst laufen nacheinander, ein `botStep` mit Zeitbudget blockiert ihn so lange
(schwer: etwa 500 ms).

Jede `antwort` enthält `protokoll` (diese Version: 1) und `ok`. Bei `ok: false` steht der Grund in
`fehler: {code, text}`; `text` ist deutsch und kann angezeigt werden.

| Code | Bedeutung |
| --- | --- |
| `pruefsumme` | Modelldatei fehlt in `models/SHA256SUMS` oder ihr SHA-256 passt nicht |
| `modell` | Modelldatei unlesbar oder falscher Typ; Stufe mit Netz ohne geladene Modelle |
| `laden` | eine Modelldatei oder `SHA256SUMS` ließ sich nicht holen (Netz, HTTP-Status) |
| `konfiguration` | `newGame`: Konfiguration ungültig |
| `regeln` | `newGame`: Preset unbekannt, Varianten oder Sonderkarten-Auswahl (gibt es in Version 1 noch nicht) |
| `stufe` | `newGame`: Stufe bzw. Bot-Angabe unbekannt |
| `keine_partie` | noch kein `newGame` |
| `nicht_am_zug`, `mensch_am_zug` | `apply` bzw. `botStep` zur falschen Zeit |
| `illegale_aktion` | `apply` mit einer Aktion, die nicht in `legal` steht |
| `spiel_vorbei` | Partie beendet |
| `bereich` | `events` mit einer Nummer außerhalb der Liste |
| `keine_engine`, `nachricht`, `intern`, `speicher` | Programmfehler oder kein Speicher |

## Nachrichten

### `engine` (P-09)

`{typ: 'engine'}`

Lädt nur `engine.wasm`; danach gehen Partien ohne Netz (leicht). Antwort: `dauerMs`.

### `init` (P-08, P-09)

`{typ: 'init', modelle?: '../models/', policy?: 'gen004.wznn', wert?: 'wert006.wznn', fortschritt?: true}`

Lädt `engine.wasm`, holt `SHA256SUMS` und beide Modelle per `fetch` (relativ zu `worker.js`), prüft die SHA-256-Summen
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
| `mittel` | `netz` (beste Aktion des Policy-Netzes) | gen004 |
| `schwer` | `such:zeit=500ms` (Suche mit Policy-Prior und Wertnetz, 500 ms je Entscheidung) | gen004, wert006 |

Statt einer Stufe geht jede Bot-Angabe wie bei `wizard solo --gegner` im CLI, z. B. `such:samples=200` (feste Weltenzahl,
deterministisch) oder `zufall`. Die Voreinstellung des CLI-Solo-Modus (`--gegner` nicht angegeben) ist `heuristik` = **leicht**;
`--gegner netz` entspricht **mittel**, `--gegner such` entspricht **schwer**.

Mit gleichem Seed, gleichen Stufen, dem Menschen auf Sitz 0 und gleichen Zügen verläuft die Partie wie im CLI-Solo-Modus (`wizard solo
--seed …`): gleiche Verteilung, gleicher erster Geber, gleiche Bot-Züge (außer bei Zeitbudget, dort hängt die Zahl der Welten
von der Rechengeschwindigkeit ab).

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
| `ansagen`, `stiche`, `rundenstand` | je Sitz; Ansage `null` = noch offen; `rundenstand` = Punkte, wenn die Runde jetzt endete |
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

Ein Zug des Bots, der dran ist. Antwort: `amZug`, `menschAmZug`, `spielende`, `ereignisse` (neu seit dem Aufruf), `dauerMs`.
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
| `wolke` | `spieler`, `delta`, `ansage` (neu) |
| `rundenende` | `runde`, `ansagen`, `stiche`, `punkte` (der Runde), `gesamt` |
| `spielende` | `gesamt`, `sieger` |

## Prüfung der Stufe „schwer“

Stand W2: `schwer` ist die Suche mit 500 ms je Entscheidung, Policy-Prior `gen004` (k = 4, Masse 0,9) und Wertnetz `wert006`
(ein Stich Heuristik, dann Wertnetz; nur im Kartenspiel, Ansage und Trumpfwahl per Rollout). Das ist die stärkste geprüfte
Konfiguration; geändert wurde nichts. Belegt durch `bot_create_with` (`engine/bots/bot.c`: Solo-Bots bekommen beide Modelle) und
den Anzeigenamen „Such 500ms +Wert(S) +Prior“ in `state.teilnehmer`, den `tests/test_api.c` prüft.

## Tests

`tests/test_api.c` (nativ und als WebAssembly unter Node): P-01 Konfiguration, P-02 Presets, P-03 keine verdeckten Karten in
`state` (gegen die Wahrheit geprüft, nach jedem Schritt ganzer Partien), P-04 legale Aktionen und gesperrte Ansage, P-05 Stufen mit
Netz brauchen Modelle, P-06 komplette Partien, gleiche Partie bei gleichem Seed, P-07 Ereignisliste, P-08 SHA-256.
`wasm/test_worker.mjs`: P-09 Worker unter Node (Prüfsumme, unbekanntes Preset, komplette Partie gegen fünf Bots).
