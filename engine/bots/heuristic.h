/* Regelbasierter Heuristik-Bot. Er sieht nur den InfoState seines Platzes.
 *
 * Alle Zahlenwerte stehen in `HeuParams` (Defaults in `heuristic_params_default`), damit sie später getunt werden
 * können. Die Entscheidung ist deterministisch (kein Zufall); Gleichstände entscheidet die niedrigere Aktion.
 *
 * Idee: Für jede Karte wird die Chance geschätzt, den Stich zu gewinnen (`pot`: wie stark ist die Karte im Mittel,
 * `win_prob`: gewinnt sie diesen Stich). Beides rechnet mit den unbekannten Karten (`unknown`), den sicher bekannten
 * Karten und den Fehlfarben aus dem InfoState. Aus der Summe der Karten-Chancen entsteht die Ansage; beim Ausspielen
 * entscheidet, ob der Spieler noch Stiche braucht (gewinnen: billigste sichere Karte; sonst: gefährlichste sichere
 * Verlustkarte abwerfen). Das Orakel ruft dieselbe Entscheidung mit einem InfoState auf, in dem alle Hände bekannt sind. */
#ifndef WIZARD_BOTS_HEURISTIC_H
#define WIZARD_BOTS_HEURISTIC_H

#include "core/infostate.h"

typedef struct {
    /* Stichchance je Kartenart (Ansage und Kostenrang beim Ausspielen) */
    double p_fool;          /* Narr */
    double p_fairy;         /* Fee: gewinnt nur, wenn der Drache im Stich liegt */
    double p_bomb;          /* Bombe: kein Stich */
    double p_shapeshifter;  /* Gestaltwandler: flexibel, mittlerer Wert */
    double p_juggler;       /* Jongleur (7½ in gewählter Farbe) */
    double p_cloud;         /* Wolke (9¾ in gewählter Farbe) */
    /* Modell der Gegner */
    double q_scale;         /* Ansage: Chance, dass eine gehaltene stärkere Karte im eigenen Stich liegt = min(1, q_scale / Runde) */
    double need_play;       /* Gegner braucht noch Stiche: spielt eine stärkere Karte mit dieser Chance */
    double noneed_play;     /* Gegner braucht keine Stiche mehr: dito */
    double bomb_weight;     /* eine ungesehene Bombe zählt wie so viele „stärkere Karten“ */
    double max_play;        /* Obergrenze für die Spielchance (verhindert log(0)) */
    /* Entscheidungen */
    double win_thr;         /* gewinnen: Karte gilt als „gewinnt wahrscheinlich“ ab dieser Chance */
    double lose_thr;        /* verlieren: Karte gilt als „verliert sicher“ bis zu dieser Chance */
    double bid_shift;       /* wird zur Summe der Karten-Chancen addiert (Neigung zu höheren Ansagen) */
    double pass_surplus;    /* Weitergabe: ab diesem Überschuss an Stichchancen wird eine starke Karte abgegeben */
} HeuParams;

HeuParams heuristic_params_default(void);
/* Dieselben Defaults als unveränderlicher Wert mit fester Adresse (für `Bot.ctx`; threadsicher, ohne Initialisierung). */
const HeuParams *heuristic_params_ref(void);

/* Wählt eine legale Aktion für den Betrachter des InfoState (muss am Zug sein). `p` darf NULL sein (Defaults). */
Action heuristic_choose(const HeuParams *p, const InfoState *is);

/* Orakel: dieselbe Entscheidung, aber mit perfekter Information. `truth` ist der echte Rundenzustand. Nur für die
 * Bot-Vergleich gedacht (siehe bots/bot.h). */
Action heuristic_choose_oracle(const HeuParams *p, const RoundState *truth, const InfoState *is);

/* Rollout-Politik der Suche: dieselbe Entscheidung für den Spieler am Zug (`truth->current`) im echten (bzw. gezogenen)
 * Rundenzustand, mit perfekter Information innerhalb dieser Welt. Kein InfoState-Verlauf: Der Betrachter-Zustand wird
 * direkt aus dem RoundState gefüllt. Die Phase muss eine Entscheidung verlangen. */
Action heuristic_choose_truth(const HeuParams *p, const RoundState *truth);
/* Wie heuristic_choose_truth; mit `realistic_bids` bietet jeder Spieler in der Ansagephase so, wie der echte Heuristik-Bot es
 * täte: aus seiner eigenen Sicht (eigene Hand, alle anderen Karten unbekannt) statt mit perfekter Information. Das Spiel selbst
 * bleibt perfekt informiert. */
Action heuristic_choose_truth_ex(const HeuParams *p, const RoundState *truth, bool realistic_bids);

/* Ansage-Schätzung der Heuristik (Summe der Stichchancen + `bid_shift`), nicht gerundet. */
double heuristic_bid_estimate(const HeuParams *p, const InfoState *is);

/* Summe der Stichchancen der Hand (erwartete Stichzahl bei Spielbeginn); für Anzeige und Tests. */
double heuristic_expected_tricks(const HeuParams *p, const InfoState *is);

#endif
