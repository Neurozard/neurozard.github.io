/* Simulator für Bot-Partien: Spielstand, Wahrheit und ein InfoState je beobachtetem Platz.
 *
 * Die Kartenverteilung hängt nur vom Verteil-Seed ab (nicht von den Aktionen der Spieler): Runde r wird mit einem
 * aus (Verteil-Seed, r) abgeleiteten Generator gemischt. So lässt sich dieselbe Verteilung mehrfach spielen
 * (Duplikat-Vergleich von Bots). Die InfoStates bekommen nur Ereignisse in ihrer Sicht (`event_view_for`). */
#ifndef WIZARD_CORE_SIM_H
#define WIZARD_CORE_SIM_H

#include "core/game.h"
#include "core/infostate.h"

typedef struct {
    GameState g;
    RoundState r;
    InfoState info[MAX_PLAYERS];   /* gültig für Plätze in `tracked`, solange eine Runde läuft */
    unsigned tracked;              /* Bitmaske der Plätze mit InfoState */
    uint64_t deal_seed;
    bool in_round;
} Sim;

/* Seed der Rundenverteilung (Runde r, 1-basiert). */
uint64_t sim_round_seed(uint64_t deal_seed, int round);

/* Neue Partie; `tracked` = Plätze, die einen InfoState brauchen. */
SetupStatus sim_init(Sim *s, const RuleConfig *cfg, int first_dealer, uint64_t deal_seed, unsigned tracked);
/* Teilt die nächste Runde aus und setzt die InfoStates auf. false bei Fehler. */
bool sim_start_round(Sim *s);
/* Führt die Aktion des aktuellen Spielers aus und füttert die InfoStates. `ev` darf NULL sein. false, wenn ein
 * InfoState das (wahre) Ereignis ablehnt – das wäre ein Fehler im InfoState. */
bool sim_step(Sim *s, Action a, RoundEvent *ev);
/* Verbucht die beendete Runde im Spielstand. */
void sim_finish_round(Sim *s);

#endif
