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

/* Ereignisse ab Nummer `n` (0 = alle der Partie). */
const char *api_events_since(int n);

/* SHA-256 eines Puffers als Hex (für den Browser ohne sicheren Kontext, in dem crypto.subtle fehlt). */
const char *api_sha256(const uint8_t *data, size_t len);

#endif
