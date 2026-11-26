/* Zufallsbot: wählt gleichverteilt eine legale Aktion. Treibt Fuzzing und Benchmarks. */
#ifndef WIZARD_BOTS_RANDOM_POLICY_H
#define WIZARD_BOTS_RANDOM_POLICY_H

#include "core/game.h"

/* Gleichverteilte legale Aktion; Runde darf nicht beendet sein. */
Action random_policy(const RoundState *s, Rng *rng);
/* Spielt eine Runde mit dem Zufallsbot auf allen Plätzen zu Ende. Gibt die Zahl der Aktionen zurück. */
int random_play_round(RoundState *s, Rng *rng);
/* Spielt ein komplettes Spiel (alle Runden); `g` muss initialisiert sein. */
void random_play_game(GameState *g, Rng *rng);

#endif
