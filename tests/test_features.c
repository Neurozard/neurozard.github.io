#include <math.h>

#include "core/sim.h"
#include "features/features.h"
#include "test.h"

/* Zufällige Partien; für jeden Zustand mit offener Entscheidung wird `fn` aufgerufen. */
typedef void (*DecisionFn)(const InfoState *is, void *user);

static void walk_random_games(int games, uint64_t seed, DecisionFn fn, void *user) {
    Rng rng;
    rng_seed(&rng, seed);
    static Sim sim;
    for (int g = 0; g < games; g++) {
        int players = 3 + g % 4;
        RuleConfig cfg = rule_config_default(players);
        if (sim_init(&sim, &cfg, g % players, rng_next(&rng), (1u << players) - 1) != SETUP_OK) { CHECK(0); return; }
        while (!game_is_over(&sim.g)) {
            CHECK(sim_start_round(&sim));
            while (!round_is_over(&sim.r)) {
                int p = sim.r.current;
                fn(&sim.info[p], user);
                Action legal[MAX_LEGAL_ACTIONS];
                int n = round_legal_actions(&sim.r, legal);
                CHECK(sim_step(&sim, legal[rng_below(&rng, (uint64_t)n)], NULL));
            }
            sim_finish_round(&sim);
        }
    }
}

static void check_layout_and_finite(const InfoState *is, void *user) {
    (void)user;
    float buf[FEATURE_DIM + 16];
    for (int i = 0; i < FEATURE_DIM + 16; i++) buf[i] = NAN;
    features_encode(is, buf);
    for (int i = 0; i < FEATURE_DIM; i++)
        if (!isfinite(buf[i]) || fabsf(buf[i]) > 8.0f) { CHECK(0); return; }
    for (int i = FEATURE_DIM; i < FEATURE_DIM + 16; i++)
        if (!isnan(buf[i])) { CHECK(0); return; }   /* nichts hinter dem Vektor geschrieben */
}

TEST(features_fixed_length_and_finite, "F-01") {
    CHECK_EQ_INT(features_dim_actual(), FEATURE_DIM);
    walk_random_games((int)test_n(200, 10), 11, check_layout_and_finite, NULL);
}

static void check_mask(const InfoState *is, void *user) {
    (void)user;
    uint8_t mask[NUM_ACTIONS];
    int n = features_action_mask(is, mask);
    Action legal[MAX_LEGAL_ACTIONS];
    int m = infostate_legal_own_actions(is, legal);
    CHECK_EQ_INT(n, m);
    int sum = 0;
    for (int i = 0; i < NUM_ACTIONS; i++) sum += mask[i];
    CHECK_EQ_INT(sum, m);
    for (int i = 0; i < m; i++) CHECK(mask[action_to_index(legal[i])] == 1);
}

TEST(action_mask_equals_legal_actions, "F-02") {
    walk_random_games((int)test_n(200, 10), 12, check_mask, NULL);
    InfoState is;
    memset(&is, 0, sizeof is);
    uint8_t mask[NUM_ACTIONS];
    is.cfg = rule_config_default(4);
    is.me = 0; is.current = 1;   /* nicht am Zug */
    CHECK_EQ_INT(features_action_mask(&is, mask), 0);
}

typedef struct { Rng rng; long checked, with_perm; } PermCtx;

static void check_permutation(const InfoState *is, void *user) {
    PermCtx *c = user;
    uint8_t perm[4];
    features_perm_random(is, &c->rng, perm);
    /* gültige Permutation, Trumpf bleibt */
    unsigned seen = 0;
    for (int i = 0; i < 4; i++) seen |= 1u << perm[i];
    CHECK_EQ_INT(seen, 15);
    if (is->trump >= 0) CHECK_EQ_INT(perm[is->trump], is->trump);
    InfoState pi;
    features_permute_infostate(is, perm, &pi);
    static float a[FEATURE_DIM], b[FEATURE_DIM], bp[FEATURE_DIM];
    features_encode(&pi, a);              /* erst permutieren, dann kodieren */
    features_encode(is, b);
    features_permute_vector(b, perm, bp); /* erst kodieren, dann den Vektor permutieren */
    for (int i = 0; i < FEATURE_DIM; i++)
        if (a[i] != bp[i]) { CHECK_EQ_INT(i, -1); break; }
    /* Maske der permutierten Lage = permutierte Maske; der permutierte InfoState ist in sich stimmig */
    uint8_t m0[NUM_ACTIONS], m1[NUM_ACTIONS];
    features_action_mask(is, m0);
    features_action_mask(&pi, m1);
    uint8_t m0p[NUM_ACTIONS] = {0};
    for (int i = 0; i < NUM_ACTIONS; i++)
        if (m0[i]) {
            int j = features_permute_index(i, perm);
            CHECK(j >= 0);
            if (j >= 0) m0p[j] = 1;
        }
    CHECK(memcmp(m0p, m1, NUM_ACTIONS) == 0);
    c->checked++;
    for (int i = 0; i < 4; i++) c->with_perm += perm[i] != i;
}

TEST(color_permutation_commutes_with_encoding, "F-03") {
    PermCtx c;
    memset(&c, 0, sizeof c);
    rng_seed(&c.rng, 5);
    walk_random_games((int)test_n(120, 8), 13, check_permutation, &c);
    CHECK(c.checked > 500);
    CHECK(c.with_perm > 100);
}

TEST(permute_index_is_a_bijection, "F-03") {
    Rng rng;
    rng_seed(&rng, 9);
    InfoState is;
    memset(&is, 0, sizeof is);
    is.trump = SUIT_NONE;
    for (int t = 0; t < 30; t++) {
        uint8_t perm[4];
        features_perm_random(&is, &rng, perm);
        uint8_t hit[NUM_ACTIONS] = {0};
        for (int i = 0; i < NUM_ACTIONS; i++) {
            int j = features_permute_index(i, perm);
            CHECK(j >= 0 && j < NUM_ACTIONS);
            if (j >= 0) hit[j]++;
            /* Aktionstyp bleibt */
            CHECK_EQ_INT(action_from_index(i).type, action_from_index(j).type);
        }
        for (int i = 0; i < NUM_ACTIONS; i++) CHECK_EQ_INT(hit[i], 1);
    }
}

int main(void) {
    RUN(features_fixed_length_and_finite);
    RUN(action_mask_equals_legal_actions);
    RUN(color_permutation_commutes_with_encoding);
    RUN(permute_index_is_a_bijection);
    return test_report();
}
