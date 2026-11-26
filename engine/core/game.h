/* Spielstand über die Runden (RULES.md R-03, R-05, R-30). */
#ifndef WIZARD_CORE_GAME_H
#define WIZARD_CORE_GAME_H

#include "core/round.h"

typedef struct {
    RuleConfig cfg;
    uint8_t rounds_total;  /* R-03 */
    uint8_t round_index;   /* 0-basiert: Anzahl bereits abgeschlossener Runden; nächste Runde = Index + 1 */
    uint8_t dealer;        /* Geber der nächsten Runde */
    int16_t points[MAX_PLAYERS];
} GameState;

/* Neues Spiel; `first_dealer` gibt in der ersten Runde. Gibt SETUP_OK oder einen Fehler zurück. */
SetupStatus game_init(GameState *g, const RuleConfig *cfg, int first_dealer);
bool game_is_over(const GameState *g);
/* Startet die nächste Runde (Rundennummer = round_index + 1, Geber = g->dealer). */
SetupStatus game_start_round(const GameState *g, RoundState *r, Rng *rng);
/* Verbucht eine beendete Runde, rotiert den Geber (R-05) und erhöht den Rundenindex. */
void game_finish_round(GameState *g, const RoundState *r);
/* Bitmaske der Sieger (R-30: bei Gleichstand mehrere); nur sinnvoll, wenn das Spiel vorbei ist. */
unsigned game_winner_mask(const GameState *g);

#endif
