#include "core/card.h"
#include "core/rng.h"
#include "test.h"

/* Die Regel-ID „R-04“ steht für das Austeilen (Mischen); Determinismus ist Arbeitsregel aus CLAUDE.md. */

static void deck(uint8_t *a) {
    for (int i = 0; i < NUM_CARDS; i++) a[i] = (uint8_t)i;
}

TEST(splitmix64_reference, "R-04") {
    /* Referenzwerte von splitmix64 (Vigna) für Startzustand 1234567. */
    uint64_t st = 1234567;
    CHECK_EQ_U64(splitmix64_next(&st), 6457827717110365317ULL);
    CHECK_EQ_U64(splitmix64_next(&st), 3203168211198807973ULL);
    CHECK_EQ_U64(splitmix64_next(&st), 9817491932198370423ULL);
}

TEST(same_seed_same_sequence, "R-04") {
    Rng a, b;
    rng_seed(&a, 42);
    rng_seed(&b, 42);
    for (int i = 0; i < 1000; i++) CHECK_EQ_U64(rng_next(&a), rng_next(&b));
}

TEST(same_seed_same_shuffle, "R-04") {
    uint8_t x[NUM_CARDS], y[NUM_CARDS];
    for (uint64_t seed = 0; seed < 50; seed++) {
        Rng a, b;
        rng_seed(&a, seed);
        rng_seed(&b, seed);
        deck(x);
        deck(y);
        rng_shuffle_u8(&a, x, NUM_CARDS);
        rng_shuffle_u8(&b, y, NUM_CARDS);
        CHECK(memcmp(x, y, NUM_CARDS) == 0);
    }
}

TEST(different_seeds_different_shuffles, "R-04") {
    enum { SEEDS = 200 };
    static uint8_t decks[SEEDS][NUM_CARDS];
    for (int s = 0; s < SEEDS; s++) {
        Rng r;
        rng_seed(&r, (uint64_t)s);
        deck(decks[s]);
        rng_shuffle_u8(&r, decks[s], NUM_CARDS);
    }
    int collisions = 0;
    for (int i = 0; i < SEEDS; i++)
        for (int j = i + 1; j < SEEDS; j++)
            if (memcmp(decks[i], decks[j], NUM_CARDS) == 0) collisions++;
    CHECK_EQ_INT(collisions, 0);
}

TEST(shuffle_is_permutation, "R-04") {
    Rng r;
    rng_seed(&r, 7);
    uint8_t a[NUM_CARDS];
    for (int k = 0; k < 100; k++) {
        deck(a);
        rng_shuffle_u8(&r, a, NUM_CARDS);
        CardSet s = CARDSET_EMPTY;
        for (int i = 0; i < NUM_CARDS; i++) s = cs_add(s, a[i]);
        CHECK(s == CARDSET_ALL);
    }
    /* Randfälle: leeres Array und ein Element. */
    uint8_t one = 5;
    rng_shuffle_u8(&r, &one, 1);
    CHECK_EQ_INT(one, 5);
    rng_shuffle_u8(&r, NULL, 0);
}

TEST(shuffle_uniform_positions, "R-04") {
    /* Jede Karte soll an jeder Position gleich oft landen. 67 000 Mischungen →
     * Erwartung 1000 pro Feld (σ ≈ 31). Chi-Quadrat mit 66² = 4356 Freiheitsgraden
     * (σ ≈ 93); Schranke weit oben, da der Seed fest ist und nur grobe Fehler zählen. */
    enum { TRIALS = 67000 };
    static uint32_t counts[NUM_CARDS][NUM_CARDS];
    Rng r;
    rng_seed(&r, 2026);
    uint8_t a[NUM_CARDS];
    for (int t = 0; t < TRIALS; t++) {
        deck(a);
        rng_shuffle_u8(&r, a, NUM_CARDS);
        for (int p = 0; p < NUM_CARDS; p++) counts[a[p]][p]++;
    }
    const double expected = (double)TRIALS / NUM_CARDS;
    double chi2 = 0;
    uint32_t lo = UINT32_MAX, hi = 0;
    for (int c = 0; c < NUM_CARDS; c++)
        for (int p = 0; p < NUM_CARDS; p++) {
            double d = counts[c][p] - expected;
            chi2 += d * d / expected;
            if (counts[c][p] < lo) lo = counts[c][p];
            if (counts[c][p] > hi) hi = counts[c][p];
        }
    printf("    chi² = %.1f (df 4356), Feld min %u / max %u (erwartet 1000)\n", chi2, lo, hi);
    CHECK(chi2 > 4356 - 6 * 93.3 && chi2 < 4356 + 6 * 93.3);
    CHECK(lo > 800 && hi < 1200);
}

TEST(shuffle_uniform_permutations, "R-04") {
    /* Alle 24 Permutationen von 4 Elementen etwa gleich häufig. */
    enum { TRIALS = 240000 };
    uint32_t counts[256] = {0};
    Rng r;
    rng_seed(&r, 99);
    for (int t = 0; t < TRIALS; t++) {
        uint8_t a[4] = {0, 1, 2, 3};
        rng_shuffle_u8(&r, a, 4);
        counts[a[0] * 64 + a[1] * 16 + a[2] * 4 + a[3]]++;
    }
    int distinct = 0;
    for (int i = 0; i < 256; i++)
        if (counts[i]) {
            distinct++;
            CHECK(counts[i] > 9500 && counts[i] < 10500); /* σ ≈ 98 */
        }
    CHECK_EQ_INT(distinct, 24);
}

TEST(rng_below_range_and_uniformity, "R-04") {
    Rng r;
    rng_seed(&r, 1);
    CHECK_EQ_U64(rng_below(&r, 0), 0);
    CHECK_EQ_U64(rng_below(&r, 1), 0);
    uint32_t counts[7] = {0};
    for (int i = 0; i < 70000; i++) {
        uint64_t v = rng_below(&r, 7);
        CHECK(v < 7);
        if (v < 7) counts[v]++;
    }
    for (int i = 0; i < 7; i++) CHECK(counts[i] > 9500 && counts[i] < 10500);
    for (int i = 0; i < 1000; i++) {
        double d = rng_double(&r);
        CHECK(d >= 0.0 && d < 1.0);
    }
}

int main(void) {
    RUN(splitmix64_reference);
    RUN(same_seed_same_sequence);
    RUN(same_seed_same_shuffle);
    RUN(different_seeds_different_shuffles);
    RUN(shuffle_is_permutation);
    RUN(shuffle_uniform_positions);
    RUN(shuffle_uniform_permutations);
    RUN(rng_below_range_and_uniformity);
    return test_report();
}
