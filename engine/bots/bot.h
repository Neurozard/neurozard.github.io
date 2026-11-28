/* Bot-Schnittstelle und Registry.
 *
 * Ein Bot sieht ausschließlich den InfoState seines Platzes, nie den RoundState; Schummeln ist damit strukturell
 * ausgeschlossen. Einzige Ausnahme ist das Orakel (`orakel`): Es hat eine eigene, deutlich benannte Schnittstelle
 * (`OracleChoose`), bekommt zusätzlich den echten Rundenzustand und ist nur für Bot-gegen-Bot-Vergleiche erlaubt (BOT_FOR_VERGLEICH). */
#ifndef WIZARD_BOTS_BOT_H
#define WIZARD_BOTS_BOT_H

#include <stdbool.h>
#include <stddef.h>

#include "bots/search.h"
#include "bots/netmodel.h"
#include "core/infostate.h"
#include "core/rng.h"

typedef struct Bot {
    const char *name;     /* z. B. "heuristik" */
    const char *detail;   /* z. B. Parameter oder Generation, für die Anzeige (bei `such`: siehe bot_detail) */
    Action (*choose)(struct Bot *self, const InfoState *is, Rng *rng);
    void *ctx;            /* bot-eigener Zustand (nur lesen; außerhalb des heißen Pfads angelegt) */
    SearchParams sp;      /* nur `such`: Parameter der Such-Engine (liegen im Bot, damit Kopien eigenständig bleiben) */
    char detail_buf[96];  /* `such`, `ismcts`, `netz`: Text für die Anzeige, z. B. „PIMC 400 Welten“, „Netz Gen 1 (512-512-256)“ */
    const NetModel *model;/* nur `netz`: das Modell (unveränderlich, gehört dem Zwischenspeicher) */
    double temp;          /* nur `netz`: Temperatur der Auswahl (0 = beste Aktion, > 0 = Ziehen aus Policy^(1/temp)) */
} Bot;

/* Anzeigetext der Parametrisierung („regelbasiert“, „PIMC 400 Welten“). */
const char *bot_detail(const Bot *b);

/* Schnittstelle des Orakels: sieht zusätzlich die Wahrheit. NUR für Bot-Vergleiche (Obergrenze der Spielstärke). */
typedef Action (*OracleChoose)(const Bot *self, const RoundState *truth_ORAKEL_SCHUMMELT, const InfoState *is,
                               Rng *rng);

/* Wo der Bot eingesetzt werden soll. */
typedef enum { BOT_FOR_VERGLEICH = 0, BOT_FOR_SOLO } BotUse;

/* Ein Platz im Bot-Vergleich: gewöhnlicher Bot oder Orakel (dann ist `oracle` gesetzt und `bot.choose` unbenutzbar). */
typedef struct {
    Bot bot;
    OracleChoose oracle;
} SeatBot;

/* Erzeugt einen Bot aus seiner Angabe `name` oder `name:parameter` (groß/klein egal), z. B. `such:samples=400,ziel=eigen`
 * (`such`/`ismcts`: siehe search_params_apply, `netz`: modell, temp). false mit Meldung in `err`, wenn der Name unbekannt ist oder
 * der Bot für diese Verwendung nicht erlaubt ist (Orakel nur BOT_FOR_VERGLEICH) oder ein Modell fehlt bzw. nicht passt (`netz`).
 * `netz:modell=models/netz.wznn[,temp=0.5]`: wählt nach dem Policy-Kopf des Modells (Groß-/Kleinschreibung des Pfads bleibt). */
bool bot_create(const char *name, BotUse use, SeatBot *out, char *err, size_t cap);

/* Fertig geladene Modelle für bot_create_with (z. B. aus dem Speicher, netmodel_from_mem); sie müssen den Bot überleben. */
typedef struct {
    const NetModel *policy;            /* `netz` ohne modell=, Standard-Prior von `such` */
    const struct WertModel *wert;      /* Standard-Wertnetz von `such` */
} BotModels;

/* Wie bot_create, liest aber nie den Modell-Index (models/AKTUELL, AKTUELL-WERT): `netz` ohne Modell und die Standards von `such`
 * (gegen Menschen: Prior k = 4, Masse 0,9, Wertnetz) kommen aus `models`. Fehlt dort das Policy-Modell, lehnt `netz` ohne modell= ab;
 * fehlt eines bei `such`, sucht der Bot ohne. bot_create(…) entspricht bot_create_with(…, NULL) mit dem Modell-Index. */
bool bot_create_with(const char *name, BotUse use, const BotModels *models, SeatBot *out, char *err, size_t cap);

/* Namen aller Bots (für Hilfe und Fehlermeldungen). */
const char *bot_names_text(void);

/* Eine Entscheidung des Platzes treffen (Orakel bekommt `truth`, andere ignorieren sie). */
Action seatbot_choose(SeatBot *b, const RoundState *truth, const InfoState *is, Rng *rng);

/* Dieselbe Entscheidung wie seatbot_choose, bei `such` aber in Scheiben (search_step, search_hurry; siehe bots/search.h).
 * Liefert die laufende Suche oder NULL; bei NULL steht die Aktion schon in *now (anderer Bot, Heuristik-Phase, keine Suche möglich).
 * seatbot_end beendet die Suche (gibt sie frei) und liefert die Aktion. Mit fester Weltzahl gleich seatbot_choose. */
SearchJob *seatbot_begin(SeatBot *b, const RoundState *truth, const InfoState *is, Rng *rng, Action *now);
Action seatbot_end(SearchJob *j, const InfoState *is);

/* Anzeigename, z. B. „Heuristik“, „Zufall“, „Orakel“, „Such“. */
const char *bot_display_name(const char *name);
/* Kurzer Anzeigename mit Parametrisierung: „Heuristik“, „Such 400“, „Such 200 rel Gew“, „ISMCTS 200“. */
void bot_label(const Bot *b, char *buf, size_t cap);

/* Liest den nächsten Eintrag einer durch Komma getrennten Bot-Liste. Angaben der Form `schluessel=wert` (ohne Doppelpunkt)
 * gehören zum vorigen Eintrag (`such:samples=400,ziel=eigen,heuristik` = zwei Einträge). *pp zeigt danach hinter den
 * Eintrag (auf den nächsten oder das Ende). false bei leerem Eintrag, zu langem Eintrag oder einem Komma am Ende. */
bool bot_list_next(const char **pp, char *item, size_t cap);

#endif
