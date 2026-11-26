/* Sampler (RULES.md S-01 … S-05): gültige Welten, Gleichverteilung, Sackgassen, echte InfoStates. */
#include <math.h>
#include <stdlib.h>

#include "bots/sampler.h"
#include "helpers.h"
#include "sampler_fuzz_core.h"

/* Synthetischer InfoState nur für den Sampler: Spieler 0 ist der Betrachter, Runde `round`, noch kein Stich gespielt. */
static InfoState synth(int n, int round, CardSet unknown, int stack_size) {
    InfoState is;
    memset(&is, 0, sizeof is);
    is.cfg = rule_config_default(n);
    is.me = 0;
    is.round = (uint8_t)round;
    is.phase = PHASE_PLAY;
    is.current = 0;
    is.werewolf_player = NO_PLAYER;
    is.trump = SUIT_NONE;
    is.trick_suit = SUIT_NONE;
    is.stack_size = (uint8_t)stack_size;
    is.unknown = unknown;
    return is;
}

/* Alle Verteilungen aufzählen (Brute Force), die zu den Nebenbedingungen passen. */
typedef struct {
    CardSet h[MAX_PLAYERS], st;
} Sol;
typedef struct {
    const InfoState *is;
    Card c[NUM_CARDS];
    int nc;
    int cap[MAX_PLAYERS + 1];
    CardSet h[MAX_PLAYERS + 1];
    Sol *out;
    int nout;
} Enum;

static void enum_rec(Enum *E, int k) {
    int n = E->is->cfg.players;
    if (k == E->nc) {
        Sol *s = &E->out[E->nout++];
        for (int p = 0; p < n; p++) s->h[p] = E->h[p];
        s->st = E->h[n];
        return;
    }
    Card c = E->c[k];
    for (int g = 0; g <= n; g++) {
        if (E->cap[g] == 0) continue;
        if (g < n && card_is_number(c) && ((E->is->void_suits[g] >> card_suit(c)) & 1)) continue;
        E->cap[g]--;
        E->h[g] = cs_add(E->h[g], c);
        enum_rec(E, k + 1);
        E->h[g] = cs_remove(E->h[g], c);
        E->cap[g]++;
    }
}

static int enumerate(const InfoState *is, Sol *out) {
    Enum E;
    memset(&E, 0, sizeof E);
    E.is = is;
    E.out = out;
    int n = is->cfg.players;
    Card c;
    CS_FOREACH(c, is->unknown) E.c[E.nc++] = c;
    for (int p = 0; p < n; p++)
        if (p != is->me) E.cap[p] = infostate_hand_size(is, p) - cs_count(is->known[p]);
    E.cap[n] = is->stack_size;
    enum_rec(&E, 0);
    return E.nout;
}

/* χ²-Schranke bei Signifikanz 1e-4 (Wilson-Hilferty). */
static double chi2_limit(int df) {
    double z = 3.72, a = 2.0 / (9.0 * df);
    double t = 1.0 - a + z * sqrt(a);
    return df * t * t * t;
}

static void check_uniform(const InfoState *is, uint64_t seed, int per_solution, const char *what) {
    static Sol sols[4000];
    int K = enumerate(is, sols);
    CHECK(K > 1 && K < 4000);
    long *cnt = calloc((size_t)K, sizeof *cnt);
    Rng rng;
    rng_seed(&rng, seed);
    SamplerStats st = {0};
    long N = (long)K * per_solution;
    int n = is->cfg.players, bad = 0;
    for (long i = 0; i < N; i++) {
        CardSet h[MAX_PLAYERS], stack;
        if (!sampler_deal(is, &rng, h, &stack, &st)) { bad++; continue; }
        int idx = -1;
        for (int k = 0; k < K && idx < 0; k++) {
            bool same = sols[k].st == stack;
            for (int p = 0; p < n && same; p++)
                if (p != is->me && (sols[k].h[p] | is->known[p]) != h[p]) same = false;
            if (same) idx = k;
        }
        if (idx < 0) bad++;
        else cnt[idx]++;
    }
    CHECK_EQ_INT(bad, 0);   /* jede Ziehung ist eine der aufgezählten Lösungen */
    double chi = 0, e = (double)N / K;
    for (int k = 0; k < K; k++) chi += (cnt[k] - e) * (cnt[k] - e) / e;
    printf("    %s: %d Lösungen, %ld Ziehungen, chi² = %.1f (Grenze %.1f), Neuversuche %" PRIu64 ", Backtracking %" PRIu64 "\n", what, K, N, chi,
           chi2_limit(K - 1), st.restarts, st.backtracks);
    CHECK(chi < chi2_limit(K - 1));
    free(cnt);
}

TEST(sampler_uniform_without_constraints, "S-02") {
    /* Drei Spieler, Runde 3: p2 braucht 1 Karte (2 bekannt), p3 braucht 2 (1 bekannt), Stapel 3: 6 unbekannte Karten,
     * 60 Lösungen. */
    CardSet unk = cs_single(card_make(0, 1)) | cs_single(card_make(0, 2)) | cs_single(card_make(1, 1)) |
                  cs_single(card_make(1, 2)) | cs_single(card_make(2, 5)) | cs_single(CARD_WIZARD_FIRST);
    InfoState is = synth(3, 3, unk, 3);
    is.known[1] = cs_single(card_make(3, 1)) | cs_single(card_make(3, 2));
    is.known[2] = cs_single(card_make(3, 3));
    check_uniform(&is, 11, (int)test_n(200, 60), "ohne Einschränkung");
}

TEST(sampler_uniform_with_voids_and_deadends, "S-02/S-03") {
    /* Sackgassen-Falle: Spieler 1 hat kein Rot, Spieler 2 kein Blau; blau 1–2 und rot 1–4 unbekannt. Spieler 1 muss beide
     * blauen Karten halten, sonst gibt es keine Lösung; der Schritt-für-Schritt-Zug läuft oft in eine Sackgasse. */
    CardSet unk = cs_single(card_make(0, 1)) | cs_single(card_make(0, 2));
    for (int v = 1; v <= 4; v++) unk |= cs_single(card_make(1, v));
    InfoState is = synth(3, 2, unk, 2);
    is.void_suits[1] = 1u << SUIT_RED;
    is.void_suits[2] = 1u << SUIT_BLUE;
    check_uniform(&is, 12, (int)test_n(500, 150), "Sackgasse");
}

TEST(sampler_uniform_mixed_constraints, "S-02") {
    CardSet unk = 0;
    for (int v = 1; v <= 3; v++) unk |= cs_single(card_make(0, v)) | cs_single(card_make(1, v));
    InfoState is = synth(4, 3, unk, 1);   /* 3 Gegner à 3 Karten: 4 + 3 + 3 … */
    is.known[3] = cs_single(card_make(2, 1)) | cs_single(card_make(2, 2));   /* Spieler 3 braucht noch 1 */
    is.void_suits[1] = 1u << SUIT_BLUE;
    is.void_suits[2] = 1u << SUIT_RED;
    /* Spieler 1: 3 Plätze, Spieler 2: 3 Plätze, Spieler 3: 1 Platz, Stapel 1 → 8 Karten nötig, 6 vorhanden */
    is.unknown = unk | cs_single(card_make(3, 1)) | cs_single(card_make(3, 2));
    check_uniform(&is, 13, (int)test_n(40, 12), "gemischt");
}

TEST(sampler_many_voids_still_solvable, "S-03") {
    /* Sechs Spieler, Runde 10, alle Gegner ohne drei Farben und nur wenige Karten der vierten: zwingt zu Sackgassen
     * oder Backtracking, die Wahrheit ist aber eine Lösung (hier konstruiert). */
    RuleConfig cfg = rule_config_default(6);
    Rng rng;
    rng_seed(&rng, 77);
    int solved = 0, tries = 0;
    for (int t = 0; t < (int)test_n(300, 60); t++) {
        RoundState s;
        if (round_init(&s, &cfg, 10, t % 6, &rng) != SETUP_OK) { CHECK(0); return; }
        InfoState is;
        CHECK(infostate_from_round(&is, &s, 0));
        /* Künstlich viele Fehlfarben, die zur Wahrheit passen. */
        for (int p = 1; p < 6; p++)
            for (int su = 0; su < NUM_SUITS; su++)
                if (!(s.hands[p] & cs_suit_mask(su))) is.void_suits[p] |= (uint8_t)(1u << su);
        for (int k = 0; k < 5; k++) {
            RoundState w;
            SamplerStats st = {0};
            tries++;
            if (sampler_draw(&is, &rng, &w, &st)) {
                solved++;
                CHECK(round_validate(&w) == NULL);
                CHECK(infostate_consistent_with(&is, &w));
            }
        }
    }
    CHECK_EQ_INT(solved, tries);
}

TEST(sampler_worlds_from_real_infostates, "S-04/I-07") {
    SamplerFuzzStats st;
    int failed = samplerfuzz_run((uint64_t)test_n(3000, 250), 4242, 1, stdout, &st);
    CHECK_EQ_INT(failed, 0);
    CHECK_EQ_U64(st.sampler.failures, 0);
    CHECK(st.worlds > 1000);
    CHECK(st.differs > st.worlds / 4);    /* die Welten sind wirklich verschieden von der Wahrheit */
    printf("    %" PRIu64 " Runden, %" PRIu64 " Welten, Neuversuche %" PRIu64 ", Backtracking %" PRIu64 "\n", st.rounds, st.worlds,
           st.sampler.restarts, st.sampler.backtracks);
}

TEST(sampler_deterministic_per_seed, "S-05") {
    RuleConfig cfg = rule_config_default(4);
    Rng rng;
    rng_seed(&rng, 5);
    RoundState s;
    CHECK(round_init(&s, &cfg, 5, 1, &rng) == SETUP_OK);
    InfoState is;
    CHECK(infostate_from_round(&is, &s, 2));
    Rng a, b;
    rng_seed(&a, 99);
    rng_seed(&b, 99);
    for (int i = 0; i < 20; i++) {
        RoundState x, y;
        CHECK(sampler_draw(&is, &a, &x, NULL));
        CHECK(sampler_draw(&is, &b, &y, NULL));
        CHECK(memcmp(x.hands, y.hands, sizeof x.hands) == 0 && x.stack == y.stack);
    }
}

TEST(sampler_bid_weight_prefers_plausible_hands, "S-06") {
    /* Spieler 2 hat 3 angesagt: Eine Welt mit starker Hand (Wizards) ist plausibler als eine mit lauter Narren. */
    RuleConfig cfg = rule_config_default(4);
    RoundState s;
    setup_round(&s, cfg, 4, 3, 3, "b1 b2 b3 | W W W | r1 r2 r3 | g1 g2 g3", "y4");
    InfoState is;
    CHECK(infostate_from_round(&is, &s, 0));
    is.phase = PHASE_PLAY;       /* Ansagen als gemacht behandeln: nur die Gewichtung wird geprüft */
    is.bids[1] = 3;
    RoundState strong = s, weak = s;
    strong.hands[1] = cs_single(52) | cs_single(53) | cs_single(54);
    weak.hands[1] = cs_single(56) | cs_single(57) | cs_single(58);
    double ws = sampler_bid_weight(&is, &strong, 1.0), ww = sampler_bid_weight(&is, &weak, 1.0);
    printf("    Gewicht starke Hand %.3f, schwache Hand %.3g\n", ws, ww);
    CHECK(ws > 20 * ww);
    CHECK(ws <= 1.0 && ww > 0);
    /* Resampling liefert gültige Welten. */
    Rng rng;
    rng_seed(&rng, 8);
    for (int i = 0; i < 50; i++) {
        RoundState w;
        CHECK(sampler_draw_weighted(&is, &rng, 8, 1.0, &w, NULL));
        CHECK(infostate_consistent_with(&is, &w));
    }
}

int main(void) {
    RUN(sampler_uniform_without_constraints);
    RUN(sampler_uniform_with_voids_and_deadends);
    RUN(sampler_uniform_mixed_constraints);
    RUN(sampler_many_voids_still_solvable);
    RUN(sampler_worlds_from_real_infostates);
    RUN(sampler_deterministic_per_seed);
    RUN(sampler_bid_weight_prefers_plausible_hands);
    return test_report();
}
