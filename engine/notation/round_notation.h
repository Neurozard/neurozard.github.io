/* Kurznotation für Aktionen, Hände und Rundenausgabe (ergänzt card_notation.h; RULES.md Abschnitt 10). */
#ifndef WIZARD_NOTATION_ROUND_NOTATION_H
#define WIZARD_NOTATION_ROUND_NOTATION_H

#include <stddef.h>
#include <stdio.h>

#include "core/round.h"
#include "notation/card_notation.h"

/* Liest eine Aktion; die Bedeutung des Tokens hängt von der Phase der Runde ab:
 *   PLAY            Karte wie in N-05: `y10`, `W`, `JO:r`, `WO:g`, `GW:W`, `GW:N`
 *   JUGGLER_PASS    Karte ohne Zusatz: `y10`, `W`, …
 *   BIDDING         Zahl 0–20
 *   TRUMP/WEREWOLF  Farbbuchstabe `b r g y` oder `none` (auch `-`)
 *   CLOUD_ADJUST    `+1` oder `-1`
 * Es wird nur gelesen, nicht auf Legalität geprüft. */
NotationError notation_parse_action(const RoundState *s, const char *tok, Action *out);
/* Kanonische Ausgabe in derselben Schreibweise. */
NotationError notation_format_action(Action a, char *buf, size_t cap);

/* Baut eine Runde aus Notation auf. `hands`: Hände der Spieler 0…n-1 durch `|` getrennt, Karten durch
 * Leerzeichen (z. B. "y10 r3 W | b5 N g2 | …"); `trump_card`: aufgedeckte Karte, NULL/""/"-" = keine. */
SetupStatus round_setup_notation(RoundState *s, const RuleConfig *cfg, int round, int dealer,
                                 const char *hands, const char *trump_card);

/* Lesbare Ausgabe mit Kurznotation. */
void round_print(const RoundState *s, FILE *f);

#endif
