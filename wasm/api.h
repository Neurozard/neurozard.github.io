/* Schnittstelle der Engine für den Browser: Solo-Partie gegen Bots, Austausch als JSON-Text (Beschreibung: wasm/PROTOKOLL.md).
 *
 * Jede Funktion liefert ein JSON-Objekt mit "protokoll" (API_PROTOKOLL) und "ok"; bei "ok": false zusätzlich "fehler": {"code", "text"}.
 * Der zurückgegebene Text gehört der Engine und gilt bis zum nächsten Aufruf einer api_-Funktion.
 *
 * Die Antworten zeigen nur, was der Mensch am Tisch sehen darf: Hände der Bots, verdeckter Stapel und fremde Weitergaben kommen
 * nicht vor (Grundlage ist der InfoState des Menschen und event_view_for). */
#ifndef WIZARD_WASM_API_H
#define WIZARD_WASM_API_H

#include <stddef.h>
#include <stdint.h>

#define API_PROTOKOLL 1
#define API_BEDENKZEIT_MIN 500
#define API_BEDENKZEIT_MAX 1500
#define API_SPIELSTAND_FORMAT 1

/* Modelle aus dem Inhalt der Modelldateien (Policy-Netz, Wertnetz); ersetzt vorher geladene und beendet dann eine laufende Partie.
 * Ohne Modelle gibt es nur Stufen ohne
 * Netz (leicht, heuristik, zufall). */
const char *api_load_models(const uint8_t *policy, size_t policy_len, const uint8_t *wert, size_t wert_len);

/* Neue Partie; ersetzt eine laufende. Konfiguration siehe PROTOKOLL.md. Danach ist entweder der Mensch oder ein Bot am Zug. */
const char *api_new_game(const char *config_json);

/* Sicht des Menschen. */
const char *api_state(void);

/* Legale Aktionen des Menschen (leer, wenn er nicht am Zug ist), mit Typ und Anzeigetext; dazu gesperrte Ansagen mit Grund. */
const char *api_legal(void);

/* Aktion des Menschen ausführen (`aktion` = "id" aus api_legal). Liefert die neuen Ereignisse. */
const char *api_apply(int aktion);

/* Nächster Zug eines Bots (nur, wenn ein Bot am Zug ist). Liefert die neuen Ereignisse. `zeit_ms` ist die Bedenkzeit der Stufe
 * „schwer“ für diese Entscheidung, begrenzt auf API_BEDENKZEIT_MIN … API_BEDENKZEIT_MAX; 0 = Minimum. Andere Bots übergehen sie. */
const char *api_bot_step(int zeit_ms);

/* Derselbe Zug wie api_bot_step, aber in Scheiben: api_bot_begin startet ihn. Ist er ohne Suche entschieden (andere Stufe, keine Wahl,
 * Phase der Heuristik), kommt die Antwort von api_bot_step. Sonst {"rechnet": true, "welten": n}; dann api_bot_slice, bis die Antwort
 * von api_bot_step kommt. Jede Scheibe rechnet ganze Bündel von Welten, bis `scheibe_ms` um ist (0 = bis zum Ende). `beeilen` ≠ 0:
 * Die Suche endet, sobald die Untergrenze an Welten (search_hurry_min) erreicht ist; mit fester Weltzahl wirkt das nicht. Mit fester
 * Weltzahl ist der Zug bitgleich mit api_bot_step. api_new_game, api_import und das Laden der Modelle verwerfen eine laufende Suche. */
const char *api_bot_begin(int zeit_ms);
const char *api_bot_slice(int scheibe_ms, int beeilen);

/* Ereignisse ab Nummer `n` (0 = alle der Partie). */
const char *api_events_since(int n);

/* Spielstand der laufenden Partie: {"format", "preset", "config": {"spieler", "mensch", "stufen"}, "seed", "aktionen": [...]} unter
 * "stand", daneben "runde", "runden", "spieler", "spielende" für die Anzeige. "aktionen" enthält jede ausgeführte Aktion (Mensch und
 * Bots) als Index; die Modelle kommen nicht vor. */
const char *api_export(void);

/* Baut die Partie aus einem Spielstand (api_export, "stand") neu auf: Seed, Konfiguration, dann jede Aktion nach Prüfung auf
 * Legalität. Bot-Aktionen kommen aus der Liste, es wird nichts neu berechnet. Bei einem Fehler (Codes "spielstand", "format",
 * "regeln", "illegale_aktion", dazu die von api_new_game) bleibt die vorige Partie unverändert. Danach steht die Partie genau dort,
 * wo sie exportiert wurde; ist ein Bot am Zug, geht es mit api_bot_step weiter. */
const char *api_import(const char *stand_json);

/* Nur für Tests (nicht exportiert): SHA-256 über den vollständigen Zustand der Partie (Simulator mit Wahrheit und allen InfoStates,
 * Bots, Aktionen, Ereignisse) als Hex. */
void api_zustand_pruefsumme(char hex[65]);

/* SHA-256 eines Puffers als Hex (für den Browser ohne sicheren Kontext, in dem crypto.subtle fehlt). */
const char *api_sha256(const uint8_t *data, size_t len);

#endif
