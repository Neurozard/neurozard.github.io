/* Determinisierung: aus einem InfoState einen vollständigen RoundState ziehen.
 *
 * Die Welt ist mit allem Bekannten verträglich: eigene Hand, gespielte und ausgeschiedene Karten, offene Trumpfkarte,
 * sicher bekannte Karten und Fehlfarben der Gegner sowie die richtigen Handgrößen. Die unbekannten Karten (`is->unknown`)
 * werden auf die unbekannten Handplätze der Gegner und den Reststapel verteilt.
 *
 * Verfahren: (1) eingeschränkt-zufällige Zuordnung, die am stärksten eingeschränkten Karten zuerst; bei einer Sackgasse
 * neu ziehen; (2) nach `SAMPLER_MAX_RESTARTS` Fehlversuchen vollständiges Backtracking; (3) danach eine Markov-Kette aus
 * zufälligen Tauschzügen (Karte aus einer Gegnerhand gegen eine beliebige andere Karte, nur wenn beide erlaubt bleiben).
 * Sie hat die Gleichverteilung über alle verträglichen Verteilungen als stationäre Verteilung und beseitigt die
 * Verzerrung der Schritt-für-Schritt-Zuordnung. */
#ifndef WIZARD_BOTS_SAMPLER_H
#define WIZARD_BOTS_SAMPLER_H

#include <stdbool.h>
#include <stdint.h>

#include "core/infostate.h"
#include "core/rng.h"

enum { SAMPLER_MAX_RESTARTS = 8 };

/* Kennzahlen (nur Zähler; je Thread getrennt führen und addieren). */
typedef struct {
    uint64_t draws;        /* gezogene Welten */
    uint64_t restarts;     /* Neuversuche nach Sackgassen */
    uint64_t backtracks;   /* Ziehungen, die auf Backtracking umgeschaltet haben */
    uint64_t failures;     /* Ziehungen ohne Lösung (darf bei echten InfoStates nie vorkommen) */
} SamplerStats;

void sampler_stats_add(SamplerStats *to, const SamplerStats *from);

/* Verteilung der unbekannten Karten: `hands[p]` (Gegner: bekannte + gezogene Karten; eigener Platz: leer) und `stack`
 * (gezogene Stapelkarten). false, wenn der InfoState in sich widersprüchlich ist (keine Lösung). */
bool sampler_deal(const InfoState *is, Rng *rng, CardSet hands[MAX_PLAYERS], CardSet *stack, SamplerStats *st);

/* Baut aus einer Verteilung den RoundState (öffentlicher Teil und eigene Hand aus dem InfoState). `current` ist der
 * Spieler am Zug laut InfoState; beim Jongleur-Weitergeben der Betrachter selbst. */
void sampler_build_world(const InfoState *is, const CardSet hands[MAX_PLAYERS], CardSet stack, RoundState *out);

/* Zieht eine Welt (sampler_deal + sampler_build_world). false bei Widerspruch. */
bool sampler_draw(const InfoState *is, Rng *rng, RoundState *out, SamplerStats *st);

/* --- Ansage-Gewichtung ------------------------------------------------------------------------------------------ */

/* Plausibilität der Welt, gegeben die bisherigen Ansagen der Gegner: je Gegner Normalverteilung der Ansage um die
 * Ansage-Schätzung der Heuristik für seine Ausgangshand (Hand zur Zeit der Ansage = jetzige Hand + schon gespielte
 * Karten), Produkt über die Gegner. `sigma` ist die Streuung in Stichen. Ergebnis in (0, 1]. */
double sampler_bid_weight(const InfoState *is, const RoundState *world, double sigma);

/* Zieht `pool` Welten und wählt eine mit Wahrscheinlichkeit proportional zum Ansage-Gewicht (Resampling). pool ≤ 1
 * entspricht sampler_draw. */
bool sampler_draw_weighted(const InfoState *is, Rng *rng, int pool, double sigma, RoundState *out, SamplerStats *st);

#endif
