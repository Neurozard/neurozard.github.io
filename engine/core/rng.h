/* Seedbarer Zufallsgenerator: xoshiro256** (Blackman/Vigna), initialisiert über splitmix64.
 * Jeder Zufall im Projekt läuft hierüber, nie über rand(). */
#ifndef WIZARD_CORE_RNG_H
#define WIZARD_CORE_RNG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t s[4];
} Rng;

/* splitmix64: erhöht *state und liefert den nächsten Wert (für Seeding/Ableitungen). */
uint64_t splitmix64_next(uint64_t *state);

/* Initialisiert den Generator aus einem 64-Bit-Seed (4 × splitmix64). */
void rng_seed(Rng *rng, uint64_t seed);

/* Nächster 64-Bit-Wert. */
uint64_t rng_next(Rng *rng);

/* Gleichverteilte Zahl in [0, n), ohne Modulo-Verzerrung (Lemire). n == 0 liefert 0. */
uint64_t rng_below(Rng *rng, uint64_t n);

/* Gleichverteilte Zahl in [0, 1). */
double rng_double(Rng *rng);

/* Fisher-Yates-Shuffle (Durstenfeld) für Karten-/Byte-Arrays. */
void rng_shuffle_u8(Rng *rng, uint8_t *a, size_t n);

#endif
