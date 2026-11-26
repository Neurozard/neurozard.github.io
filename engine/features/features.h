/* Merkmalskodierung der Netze: InfoState → Vektor fester Länge, alles aus Sicht des entscheidenden Spielers.
 *
 * Sitze sind relativ: Sitz 0 = der Betrachter, Sitz j = j Plätze links von ihm (Spielreihenfolge). Gruppen:
 *   Karten (je 67 Bits)    eigene Hand, gespielte, unbekannte (Gegnerhände + Stapel), aus dem Spiel, gegeben, erhalten,
 *                          gewählte Weitergabe, offene Trumpfkarte, sicher bekannte Karten je Gegner (5 Blöcke)
 *   Laufender Stich        je Position (5): Karte (67), angesagte Farbe (4), Gestaltwandler-Seite (2)
 *   Farben (je 4 Bits)     Stichfarbe, Trumpf, Fehlfarben je Gegner (5 Blöcke)
 *   Skalare                Runde, Spieleranzahl, Phase (= Entscheidungsart), Geber, Eröffner, Werwolf, je Sitz Ansage/Stiche/Bedarf …
 *
 * Farb-Augmentierung: Das Spiel ist symmetrisch in den vier Farben. `features_permute_infostate` / `_index` / `_vector`
 * wenden dieselbe Farbvertauschung auf den InfoState, die Aktionsindizes und den fertigen Merkmalsvektor an; es gilt
 * encode(permute(is)) == permute_vector(encode(is)) (Test). So lassen sich Trainingsbeispiele billig vertauschen.
 *
 * Bei jeder Änderung der Kodierung `FEATURE_VERSION` erhöhen: Modelle und Daten tragen sie im Kopf. */
#ifndef WIZARD_FEATURES_FEATURES_H
#define WIZARD_FEATURES_FEATURES_H

#include <stdbool.h>
#include <stdint.h>

#include "core/infostate.h"
#include "core/round.h"
#include "core/rng.h"

enum {
    FEATURE_VERSION = 1,
    FEATURE_DIM = 1374,
};

/* Tatsächliche Länge laut Layout-Lauf (Test: == FEATURE_DIM). */
int features_dim_actual(void);

/* --- Vollinfo-Merkmale (Eingabe des Wertnetzes) --------------------------------------------------------------- */
/* Für ein Bewertungsnetz, das einen RoundState MIT allen Händen bewertet (Welten der Suche, Schnappschüsse des Selbstspiels).
 * Eigene Version: jede Änderung erhöht FULL_FEATURE_VERSION. */
enum {
    FULL_FEATURE_VERSION = 1,
    FULL_FEATURE_DIM = 1090,
};
int features_full_dim_actual(void);
/* Kodiert den Zustand aus Sicht des Spielers `perspective`: Sitz 0 = er, Sitz j = j Plätze links. Alle Hände sind bekannt (je Sitz ein
 * Kartenblock), dazu gespielte Karten, aus dem Spiel, offene Trumpfkarte, laufender Stich, Farben, Skalare (u. a. wer am Zug ist) und je
 * Sitz Ansage/Stiche/Bedarf/Handgröße. Der verdeckte Stapel gehört nicht dazu (er beeinflusst den Ausgang nicht). */
void features_encode_full(const RoundState *s, int perspective, float *out);
/* Farbvertauschung (wie oben): Zustand und fertiger Vektor. Es gilt encode_full(permute(s)) == permute_vector_full(encode_full(s)). */
void features_permute_roundstate(const RoundState *in, const uint8_t perm[4], RoundState *out);
void features_permute_vector_full(const float *in, const uint8_t perm[4], float *out);
/* Zufällige erlaubte Vertauschung für diesen Zustand (Trumpf bleibt, wie features_perm_random). */
void features_perm_random_full(const RoundState *s, Rng *rng, uint8_t perm[4]);

/* Schreibt genau FEATURE_DIM Werte (alle endlich, meist 0/1, Skalare in etwa [−1, 1]). */
void features_encode(const InfoState *is, float *out);

/* Maske der legalen Aktionen des Betrachters über alle NUM_ACTIONS Indizes (1 = legal). Gibt die Zahl der legalen
 * Aktionen zurück (0, wenn er nicht am Zug ist). Entspricht genau `infostate_legal_own_actions`. */
int features_action_mask(const InfoState *is, uint8_t mask[NUM_ACTIONS]);

/* --- Farb-Augmentierung ---------------------------------------------------------------------------------------- */

/* perm[s] = neue Farbe der alten Farbe s (Permutation von 0–3). */
void features_perm_identity(uint8_t perm[4]);
/* Zufällige erlaubte Vertauschung für diesen InfoState: bei gesetztem Trumpf bleibt die Trumpffarbe stehen, die drei
 * anderen werden vertauscht (6 Möglichkeiten); bei „kein Trumpf“ oder noch nicht gewähltem Trumpf alle vier (24). */
void features_perm_random(const InfoState *is, Rng *rng, uint8_t perm[4]);
Card features_permute_card(Card c, const uint8_t perm[4]);
/* Aktionsindex unter der Vertauschung (Karten, Jongleur-/Wolke-Farbe, Trumpffarbe); −1 bei ungültigem Index. */
int features_permute_index(int idx, const uint8_t perm[4]);
/* Vertauscht alle Farben im InfoState (Karten, Trumpf, Stichfarbe, Fehlfarben, Stichverlauf, Jongleur-/Wolke-Farben). */
void features_permute_infostate(const InfoState *in, const uint8_t perm[4], InfoState *out);
/* Vertauscht die Farben in einem fertig kodierten Vektor (in != out). */
void features_permute_vector(const float *in, const uint8_t perm[4], float *out);

#endif
