/* Such-Engine (S-10 … S-19): Legalität, Determinismus, Plausibilität, Ansage-Verteilung, Zeitbudget. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bots/bot.h"
#include "bots/heuristic.h"
#include "bots/ismcts.h"
#include "bots/search.h"
#include "info_helpers.h"
#include "search_fuzz_core.h"

static SearchParams params(int samples) {
    SearchParams p = search_params_default();
    p.samples = samples;
    p.threads = 1;
    p.seed = 12345;
    return p;
}

static SearchResult *decide(const SearchParams *p, const InfoState *is) {
    SearchResult *r = malloc(sizeof *r);
    CHECK(search_decide(p, is, r));
    return r;
}

TEST(search_answers_are_legal_for_all_eight_decision_kinds, "S-10/R-31") {
    SearchFuzzStats st;
    int failed = searchfuzz_run((uint64_t)test_n(1500, 120), 31337, 4, (int)test_n(5, 4), 12, 1, stdout, &st);
    CHECK_EQ_INT(failed, 0);
    CHECK_EQ_U64(st.sampler_failures, 0);
    printf("    %" PRIu64 " Runden, %" PRIu64 " Suchen; Arten:", st.rounds, st.decisions);
    for (int k = 0; k < 8; k++) printf(" %s %" PRIu64 ";", SEARCHFUZZ_KINDS[k], st.kind[k]);
    printf("\n");
    CHECK(st.kind[0] > 0 && st.kind[1] > 0);
    if (test_full()) for (int k = 0; k < 8; k++) CHECK(st.kind[k] > 0);   /* alle acht Entscheidungsarten kamen vor */
}

TEST(search_is_deterministic_for_any_thread_count, "S-11/B-07") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Ansage, Karte und Weitergabe-Lage: gleiche Welten, gleiche Ergebnisse (bitgleich), egal wie viele Threads. */
    start(&s, is, 4, 3, 5, "W b4 r7 g2 y9 | b1 b2 b3 r1 r2 | r3 r4 g5 g6 y1 | y2 y3 y4 g7 g8", "y5");
    for (int phase = 0; phase < 2; phase++) {
        if (phase == 1) steps(&s, is, "1 1 0 1");   /* Ansagen p1 … p3, p4 */
        int me = s.current;
        const InfoState *view = &is[me];
        SearchParams p1 = params(96), p8 = params(96);
        p8.threads = 8;
        SearchResult *a = decide(&p1, view), *b = decide(&p8, view), *c = decide(&p1, view);
        CHECK_EQ_INT(a->n, b->n);
        CHECK_EQ_INT(a->best, b->best);
        for (int i = 0; i < a->n; i++) {
            CHECK(a->act[i].mean == b->act[i].mean);   /* bitgleich, nicht nur ungefähr */
            CHECK(a->act[i].se == b->act[i].se);
            CHECK_EQ_INT(a->act[i].worlds, b->act[i].worlds);
            CHECK(a->act[i].mean == c->act[i].mean);
        }
        SearchParams other = params(96);
        other.seed = 999;
        SearchResult *d = decide(&other, view);
        bool differs = false;
        for (int i = 0; i < a->n; i++) differs |= a->act[i].mean != d->act[i].mean;
        CHECK(differs);                                 /* anderer Seed, andere Welten */
        free(a); free(b); free(c); free(d);
    }
}

TEST(search_wins_with_the_only_winning_card_when_a_trick_is_needed, "S-12") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Runde 2, 3 Spieler: p1 hat angesagt 2 (beide Stiche), Zauberer und Blau 2; p2 und p3 haben Blau 9 und 11 gelegt. Nur der
     * Zauberer gewinnt den Stich, ohne ihn ist die Ansage nicht mehr erreichbar. */
    start(&s, is, 3, 0, 2, "W b2 | b9 g1 | b11 r3", "y7");
    steps(&s, is, "1 0 2 b9 b11");
    CHECK_EQ_INT(s.current, 0);
    SearchParams p = params(300);
    SearchResult *r = decide(&p, &is[0]);
    CHECK(is_play(r->act[r->best].action, "W"));
    int w = search_find(r, act_play(C("W"), 0)), l = search_find(r, act_play(C("b2"), 0));
    CHECK(w >= 0 && l >= 0);
    if (w >= 0 && l >= 0) {
        printf("    Zauberer %+.1f ±%.1f, Blau 2 %+.1f ±%.1f\n", r->act[w].mean, r->act[w].se, r->act[l].mean, r->act[l].se);
        CHECK(r->act[w].mean > r->act[l].mean + 10);
    }
    free(r);
}

TEST(search_plays_the_fool_instead_of_the_wizard_when_the_bid_is_met, "S-13") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Runde 3: p1 hat 0 angesagt und hält Zauberer, Narr, Blau 5. Blau 9 und Blau 11 liegen; der Zauberer würde den Stich
     * gewinnen (−10 pro Stich), der Narr und die Blau 5 verlieren ihn. */
    start(&s, is, 3, 0, 3, "W N b5 | b9 r1 r2 | b11 g1 g2", "y7");
    steps(&s, is, "1 1 0 b9 b11");
    CHECK_EQ_INT(s.current, 0);
    SearchParams p = params(300);
    SearchResult *r = decide(&p, &is[0]);
    Action best = r->act[r->best].action;
    CHECK(!is_play(best, "W"));
    CHECK(is_play(best, "N") || is_play(best, "b5"));
    int w = search_find(r, act_play(C("W"), 0)), n = search_find(r, act_play(C("N"), 0));
    CHECK(w >= 0 && n >= 0);
    if (w >= 0 && n >= 0) {
        printf("    Zauberer %+.1f ±%.1f, Narr %+.1f ±%.1f\n", r->act[w].mean, r->act[w].se, r->act[n].mean, r->act[n].se);
        CHECK(r->act[n].mean > r->act[w].mean + 5);
    }
    free(r);
}

TEST(search_uses_the_bomb_to_destroy_an_unwanted_trick, "S-14") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Runde 2: p1 hat 0 angesagt, hält Bombe und Blau 13. Mit Blau 13 gewinnt er den Stich (Blau 3, Blau 4 liegen); die
     * Bombe lässt ihn entfallen. */
    start(&s, is, 3, 0, 2, "B b13 | b3 g1 | b4 r3", "y7");
    steps(&s, is, "0 0 0 b3 b4");
    CHECK_EQ_INT(s.current, 0);
    SearchParams p = params(300);
    SearchResult *r = decide(&p, &is[0]);
    CHECK(is_play(r->act[r->best].action, "B"));
    int b = search_find(r, act_play(C("B"), 0)), k = search_find(r, act_play(C("b13"), 0));
    CHECK(b >= 0 && k >= 0);
    if (b >= 0 && k >= 0) {
        printf("    Bombe %+.1f ±%.1f, Blau 13 %+.1f ±%.1f\n", r->act[b].mean, r->act[b].se, r->act[k].mean, r->act[k].se);
        CHECK(r->act[b].mean > r->act[k].mean + 2);
    }
    free(r);
}

TEST(search_chooses_the_trump_suit_of_its_strong_hand, "S-14b") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Der Geber (p1) hält drei hohe Blau-Karten, der Drache ist aufgedeckt (Geber wählt Trumpf). Die Trumpfwahl muss Blau
     * bevorzugen: Ohne die eigene Ansage aus der erreichbaren Stichzahl (feste Ansage je Trumpfaktion) bietet die Heuristik im
     * Rollout zu niedrig und wertet gerade die starke Farbe ab. */
    start(&s, is, 4, 0, 5, "b13 b12 b11 r2 g3 | y1 y2 y3 y4 y5 | g1 g2 r4 r5 r6 | b1 b2 b3 b4 b5", "D");
    CHECK_EQ_INT(s.phase, PHASE_TRUMP_CHOICE);
    SearchParams p = params(300);
    SearchResult *r = decide(&p, &is[0]);
    CHECK_EQ_INT(r->act[r->best].action.type, ACT_TRUMP);
    CHECK_EQ_INT(r->act[r->best].action.arg, SUIT_BLUE);
    int blue = search_find(r, act_trump(SUIT_BLUE)), yellow = search_find(r, act_trump(SUIT_YELLOW));
    CHECK(blue >= 0 && yellow >= 0);
    if (blue >= 0 && yellow >= 0) {
        printf("    Blau %+.1f ±%.1f, Gelb %+.1f ±%.1f\n", r->act[blue].mean, r->act[blue].se, r->act[yellow].mean, r->act[yellow].se);
        CHECK(r->act[blue].mean > r->act[yellow].mean + 5);
    }
    free(r);
}

TEST(search_bids_follow_hand_strength_and_report_trick_distribution, "S-15") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 4, 3, 3, "W W D | b1 b2 b3 | r1 r2 r3 | g1 g2 g3", "y5");
    SearchParams p = params(200);
    SearchResult *r = decide(&p, &is[0]);
    CHECK(r->has_tricks);
    CHECK_EQ_INT(r->act[r->best].action.type, ACT_BID);
    CHECK(r->act[r->best].action.arg >= 2);
    /* Die Verteilung zur besten Ansage: Summe 1, die meiste Masse bei hohen Stichzahlen. */
    double sum = 0, mean_tricks = 0;
    for (int k = 0; k <= 3; k++) {
        sum += r->act[r->best].tricks[k];
        mean_tricks += k * r->act[r->best].tricks[k];
    }
    CHECK(fabs(sum - 1.0) < 1e-4);
    CHECK(mean_tricks > 2.0);
    free(r);
    start(&s, is, 4, 3, 3, "N N F | b1 b2 b3 | r1 r2 r3 | g1 g2 g3", "y5");
    r = decide(&p, &is[0]);
    CHECK(r->act[r->best].action.arg <= 1);
    CHECK(r->act[r->best].tricks[0] > 0.5);   /* mit drei Verlierern: meist kein Stich */
    free(r);
}

TEST(search_respects_the_house_rule_in_bids, "S-15/R-11") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 3, 0, 2, "W D | b1 b2 | g1 g2", "y5");
    steps(&s, is, "0 0");   /* p2, p3; p1 (Geber) darf nicht 2 ansagen */
    SearchParams p = params(100);
    SearchResult *r = decide(&p, &is[0]);
    CHECK_EQ_INT(r->n, 2);                              /* 0 und 1 (die 2 ist verboten) */
    CHECK(round_is_legal(&s, r->act[r->best].action));
    CHECK(r->act[r->best].action.arg != 2);
    free(r);
}

TEST(search_decides_immediately_when_only_one_action_is_legal, "S-16") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 3, 0, 1, "b5 | b1 | b2", "y7");
    steps(&s, is, "0 0 0");   /* Hausregel: der Geber darf nicht 1 ansagen */
    steps(&s, is, "b1 b2");
    CHECK_EQ_INT(s.current, 0);
    SearchParams p = params(500);
    SearchResult *r = decide(&p, &is[0]);
    CHECK(r->trivial);
    CHECK_EQ_INT(r->n, 1);
    CHECK_EQ_INT(r->worlds, 0);
    CHECK(is_play(r->act[0].action, "b5"));
    free(r);
}

TEST(search_time_budget_is_respected, "S-17") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 3, 0, 3, "W N b5 | b9 r1 r2 | b11 g1 g2", "y7");
    steps(&s, is, "1 1 0");
    SearchParams p = params(0);
    p.time_ms = 200;
    p.min_samples = 8;
    p.max_samples = 1000000;
    SearchResult *r = decide(&p, &is[s.current]);
    printf("    %.3f s, %d Welten\n", r->seconds, r->worlds);
    CHECK(r->worlds >= 8);
    CHECK(r->seconds >= 0.15);
    CHECK(r->seconds < 3.0);
    free(r);
    p.time_ms = 1;      /* kleinstes Budget: nur die Mindestzahl */
    r = decide(&p, &is[s.current]);
    CHECK(r->worlds >= 8 && r->worlds < 200);
    free(r);
}

TEST(search_racing_keeps_the_choice_and_drops_losers, "S-18") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 3, 0, 2, "W b2 | b9 g1 | b11 r3", "y7");
    steps(&s, is, "1 0 2 b9 b11");
    SearchParams on = params(256), off = params(256);
    off.race_z = 0;
    SearchResult *a = decide(&on, &is[0]), *b = decide(&off, &is[0]);
    CHECK_EQ_INT(a->best, b->best);
    CHECK_EQ_INT(b->act[0].worlds, 256);
    CHECK(a->act[a->best].worlds == 256);               /* die beste Aktion bleibt im Rennen */
    int fewer = 0;
    for (int i = 0; i < a->n; i++) fewer += a->act[i].worlds < 256;
    CHECK(fewer > 0);                                    /* der Verlierer wurde früh ausgeschieden */
    free(a);
    free(b);
}

TEST(search_options_run_and_stay_legal, "S-19") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 4, 3, 4, "W b4 r7 g2 | b1 b2 b3 r1 | r3 r4 g5 g6 | y2 y3 y4 g7", "y5");
    steps(&s, is, "1 1 0");
    SearchParams p = params(64);
    p.objective = SEARCH_RELATIVE;
    p.weight_bids = true;
    p.rollout_eps = 0.2;
    p.prior_bonus = 1.0;
    SearchResult *r = decide(&p, &is[s.current]);
    CHECK(round_is_legal(&s, r->act[r->best].action));
    CHECK_EQ_INT(r->worlds, 64);
    free(r);
    char err[100];
    SearchParams q = search_params_default();
    CHECK(search_params_apply(&q, "samples=77, ziel=relativ gewicht=an eps=0.1 race=0 seed=5", err, sizeof err));
    CHECK_EQ_INT(q.samples, 77);
    CHECK_EQ_INT(q.objective, SEARCH_RELATIVE);
    CHECK(q.weight_bids && q.rollout_eps == 0.1 && q.race_z == 0 && q.seed == 5);
    CHECK(search_params_apply(&q, "gebote=real", err, sizeof err));
    CHECK(q.realistic_bids);
    CHECK(search_params_apply(&q, "gebote=orakel", err, sizeof err));
    CHECK(!q.realistic_bids);
    CHECK(!search_params_apply(&q, "gebote=egal", err, sizeof err));
    CHECK(search_params_apply(&q, "zeit=1.5s", err, sizeof err));
    CHECK_EQ_INT(q.samples, 0);
    CHECK(q.time_ms == 1500);
    CHECK(!search_params_apply(&q, "samples", err, sizeof err));
    double ms;
    CHECK(search_parse_time_ms("500ms", &ms) && ms == 500);
    CHECK(search_parse_time_ms("2s", &ms) && ms == 2000);
    CHECK(!search_parse_time_ms("2m", &ms));
    char d[80];
    q = search_params_default();
    search_describe(&q, d, sizeof d);
    CHECK_EQ_STR(d, "PIMC 400 Welten");
}

TEST(search_bot_chooses_legal_actions_through_the_registry, "S-10/B-03") {
    SeatBot b;
    char err[100];
    CHECK(bot_create("such:samples=8", BOT_FOR_VERGLEICH, &b, err, sizeof err));
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 3, 0, 3, "W N b5 | b9 r1 r2 | b11 g1 g2", "y7");
    Rng rng;
    rng_seed(&rng, 5);
    int decisions = 0;
    while (!round_is_over(&s)) {
        int c = s.current;
        Action a = seatbot_choose(&b, &s, &is[c], &rng);
        CHECK(round_is_legal(&s, a));
        RoundEvent ev;
        round_apply_ev(&s, a, &ev);
        for (int p = 0; p < 3; p++) {
            RoundEvent v;
            event_view_for(&ev, p, &v);
            CHECK(infostate_observe(&is[p], &v));
        }
        decisions++;
    }
    CHECK(decisions >= 3 * 3 + 3);   /* 3 Ansagen und 9 Karten */
}

TEST(realistic_rollout_bids_equal_the_real_heuristic_bid, "S-12") {
    /* Mit `gebote=real` bietet der Rollout für den Spieler am Zug genau das, was der echte Heuristik-Bot aus seinem InfoState bietet;
     * ohne die Option sieht der Rollout alle Hände (Orakel-Gebot), das weicht in manchen Lagen ab. */
    Rng rng;
    rng_seed(&rng, 17);
    int same = 0, differ_oracle = 0, total = 0;
    for (int i = 0; i < (int)test_n(400, 80); i++) {
        RuleConfig cfg = rule_config_default(3 + (int)rng_below(&rng, 4));
        int r = 1 + (int)rng_below(&rng, (uint64_t)rounds_for_players(cfg.players));
        RoundState s;
        CHECK(round_init(&s, &cfg, r, (int)rng_below(&rng, (uint64_t)cfg.players), &rng) == SETUP_OK);
        InfoState is[MAX_PLAYERS];
        for (int p = 0; p < cfg.players; p++) CHECK(infostate_from_round(&is[p], &s, p));
        while (s.phase == PHASE_TRUMP_CHOICE || s.phase == PHASE_WEREWOLF_CHOICE) {
            Action a = heuristic_choose_truth(NULL, &s);
            RoundEvent ev;
            round_apply_ev(&s, a, &ev);
            for (int p = 0; p < cfg.players; p++) {
                RoundEvent v;
                event_view_for(&ev, p, &v);
                CHECK(infostate_observe(&is[p], &v));
            }
        }
        while (s.phase == PHASE_BIDDING) {
            Action real = heuristic_choose(NULL, &is[s.current]);
            Action rollout = heuristic_choose_truth_ex(NULL, &s, true);
            Action oracle = heuristic_choose_truth_ex(NULL, &s, false);
            total++;
            same += action_equal(real, rollout);
            differ_oracle += !action_equal(real, oracle);
            RoundEvent ev;
            round_apply_ev(&s, real, &ev);
            for (int p = 0; p < cfg.players; p++) {
                RoundEvent v;
                event_view_for(&ev, p, &v);
                CHECK(infostate_observe(&is[p], &v));
            }
        }
    }
    CHECK_EQ_INT(same, total);          /* identisch zum echten Bot */
    CHECK(differ_oracle > total / 20);  /* das Orakel-Gebot weicht dagegen deutlich ab */
}

static SearchResult *decide_ismcts(const SearchParams *p, const InfoState *is) {
    SearchResult *r = malloc(sizeof *r);
    CHECK(ismcts_decide(p, is, r));
    return r;
}

TEST(ismcts_finds_the_same_plausible_moves, "S-40") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    SearchParams p = params(120);   /* Iterationen = 120 × Zahl der Aktionen */
    start(&s, is, 3, 0, 2, "W b2 | b9 g1 | b11 r3", "y7");
    steps(&s, is, "1 0 2 b9 b11");
    SearchResult *r = decide_ismcts(&p, &is[0]);
    CHECK(is_play(r->act[r->best].action, "W"));          /* nur der Zauberer gewinnt den nötigen Stich */
    free(r);
    start(&s, is, 3, 0, 3, "W N b5 | b9 r1 r2 | b11 g1 g2", "y7");
    steps(&s, is, "1 1 0 b9 b11");
    r = decide_ismcts(&p, &is[0]);
    CHECK(!is_play(r->act[r->best].action, "W"));         /* Ansage erfüllt: kein Zauberer */
    free(r);
    start(&s, is, 3, 0, 2, "B b13 | b3 g1 | b4 r3", "y7");
    steps(&s, is, "0 0 0 b3 b4");
    r = decide_ismcts(&p, &is[0]);
    CHECK(is_play(r->act[r->best].action, "B"));          /* die Bombe zerstört den ungewollten Stich */
    free(r);
}

TEST(ismcts_is_deterministic_and_legal_in_all_phases, "S-40/S-11") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 4, 3, 5, "W b4 r7 g2 y9 | b1 b2 b3 r1 r2 | r3 r4 g5 g6 y1 | y2 y3 y4 g7 g8", "y5");
    for (int phase = 0; phase < 2; phase++) {
        if (phase == 1) steps(&s, is, "1 1 0 1");
        const InfoState *view = &is[s.current];
        SearchParams p1 = params(40), p8 = params(40);
        p8.threads = 8;
        SearchResult *a = decide_ismcts(&p1, view), *b = decide_ismcts(&p8, view);
        CHECK_EQ_INT(a->n, b->n);
        CHECK_EQ_INT(a->best, b->best);
        CHECK(round_is_legal(&s, a->act[a->best].action));
        long visits = 0;
        for (int i = 0; i < a->n; i++) {
            CHECK_EQ_INT(a->act[i].worlds, b->act[i].worlds);
            CHECK(a->act[i].mean == b->act[i].mean);
            visits += a->act[i].worlds;
        }
        CHECK(visits > 0);
        free(a);
        free(b);
    }
    SeatBot bot;
    char err[100];
    CHECK(bot_create("ismcts:samples=10", BOT_FOR_VERGLEICH, &bot, err, sizeof err));
    char lab[80];
    bot_label(&bot.bot, lab, sizeof lab);
    CHECK_EQ_STR(lab, "ISMCTS 10");
    Rng rng;
    rng_seed(&rng, 3);
    while (!round_is_over(&s)) {                       /* ein Bot spielt alle Plätze: jede Aktion legal (auch Weitergabe, Wolke) */
        Action a = seatbot_choose(&bot, &s, &is[s.current], &rng);
        CHECK(round_is_legal(&s, a));
        RoundEvent ev;
        round_apply_ev(&s, a, &ev);
        for (int p = 0; p < 4; p++) {
            RoundEvent v;
            event_view_for(&ev, p, &v);
            CHECK(infostate_observe(&is[p], &v));
        }
    }
}

/* Ergebnis bitgleich (ohne die gemessenen Zeiten). */
static bool same_bits(const SearchResult *a, const SearchResult *b) {
    if (a->n != b->n || a->best != b->best || a->worlds != b->worlds || a->trivial != b->trivial || a->has_tricks != b->has_tricks ||
        a->has_prior != b->has_prior || a->excluded != b->excluded)
        return false;
    if (memcmp(a->rank, b->rank, sizeof a->rank) || memcmp(&a->sampler, &b->sampler, sizeof a->sampler)) return false;
    for (int i = 0; i < a->n; i++) {
        const SearchActionStat *x = &a->act[i], *y = &b->act[i];
        if (!action_equal(x->action, y->action) || x->worlds != y->worlds || memcmp(&x->mean, &y->mean, sizeof x->mean) ||
            memcmp(&x->se, &y->se, sizeof x->se) || memcmp(&x->gap, &y->gap, sizeof x->gap) || memcmp(&x->gap_se, &y->gap_se, sizeof x->gap_se) ||
            memcmp(x->tricks, y->tricks, sizeof x->tricks))
            return false;
    }
    return true;
}

/* In Scheiben gerechnet: kürzeste Scheiben (eine endet nach jedem Bündel); `hurry`: nach der ersten Scheibe beeilen. */
static bool decide_sliced(const SearchParams *p, const InfoState *is, bool hurry, SearchResult *r, int *slices) {
    SearchJob *j = search_begin(p, is);
    if (!j) return false;
    *slices = 0;
    while (!search_step(j, 1e-9)) {
        if (hurry && *slices == 0) search_hurry(j);
        ++*slices;
    }
    return search_end(j, r);
}

TEST(search_in_slices_is_bit_identical_with_a_fixed_number_of_worlds, "S-20") {
    /* Zufallsrunden mit 3–6 Spielern und höchstens 5 Karten (alle Entscheidungsarten, kurze Rollouts), 2000 Entscheidungen im vollen
     * Umfang (make check, wasm/test.sh), 300 in make test: feste Weltzahl (Bündel zu 64, 2 Bündel), dazu Zeitbudget, das nie abläuft, mit Höchstzahl 32 (Bündel zu 8). Je
     * Entscheidung Ziel, Ansage-Gewichtung, Racing, Rollout-Zufall und paired zufällig; beeilen darf bei fester Weltzahl nichts ändern.
     * Beeilen mit Zeitbudget = Suche mit der Untergrenze als Höchstzahl (dieselben Bündel). */
    SearchResult *a = malloc(sizeof *a), *b = malloc(sizeof *b);
    int want = (int)test_n(2000, 300);
    int decisions = 0, timed = 0, hurried = 0, differ = 0, slices_total = 0;
    long kinds[8] = {0};
    for (uint64_t g = 0; decisions < want; g++) {
        Rng rng, crng;
        rng_seed(&rng, 0x51CE0000ULL + g);
        rng_seed(&crng, 0xC0FFEEULL ^ g);
        RuleConfig cfg;
        int round, dealer;
        fuzz_config(&rng, &cfg, &round, &dealer);
        int cap = rounds_for_players(cfg.players);
        round = 1 + (int)rng_below(&rng, (uint64_t)(cap < 5 ? cap : 5));
        RoundState s;
        CHECK(round_init(&s, &cfg, round, dealer, &rng) == SETUP_OK);
        InfoState info[MAX_PLAYERS];
        for (int p = 0; p < cfg.players; p++) CHECK(infostate_from_round(&info[p], &s, p));
        while (!round_is_over(&s)) {
            int cur = s.current;
            Action legal[MAX_LEGAL_ACTIONS];
            int nl = round_legal_actions(&s, legal);
            if (nl > 1) {
                SearchParams P = search_params_default();
                P.threads = 1;
                P.seed = (g << 8 | (uint64_t)decisions) | 1;
                if (rng_below(&crng, 4) == 0) P.objective = SEARCH_RELATIVE;
                if (rng_below(&crng, 5) == 0) P.weight_bids = true;
                if (rng_below(&crng, 3) == 0) P.rollout_eps = 0.1;
                if (rng_below(&crng, 4) == 0) P.race_z = 0;
                P.paired = rng_below(&crng, 2) == 0;
                bool is_timed = rng_below(&crng, 3) == 0;
                if (is_timed) { /* Zeitbudget, das nie abläuft: dann entscheidet die Höchstzahl, deterministisch */
                    P.samples = 0;
                    P.time_ms = 1e12;
                    P.min_samples = 8;
                    P.max_samples = 32;
                    P.hurry_samples = 16;
                    timed++;
                } else {
                    P.samples = 80;
                }
                int sl = 0;
                CHECK(search_decide(&P, &info[cur], a));
                CHECK(decide_sliced(&P, &info[cur], !is_timed, b, &sl));
                slices_total += sl;
                if (!same_bits(a, b)) differ++;
                if (is_timed) { /* beeilen nach der ersten Scheibe: endet nach 16 Welten wie eine Suche mit Höchstzahl 16 */
                    SearchParams Q = P;
                    Q.max_samples = 16;
                    CHECK(search_decide(&Q, &info[cur], a));
                    CHECK(decide_sliced(&P, &info[cur], true, b, &sl));
                    if (!same_bits(a, b) || b->worlds != 16) differ++;
                    hurried++;
                }
                kinds[s.phase]++;
                decisions++;
            }
            Action act = legal[nl == 1 ? 0 : (int)rng_below(&rng, (uint64_t)nl)];
            RoundEvent ev;
            round_apply_ev(&s, act, &ev);
            for (int p = 0; p < cfg.players; p++) {
                RoundEvent view;
                event_view_for(&ev, p, &view);
                CHECK(infostate_observe(&info[p], &view));
            }
        }
    }
    printf("    %d Entscheidungen (%d mit Zeitbudget, davon %d auch beeilt), %d Scheiben: %d Abweichungen; Phasen:", decisions, timed, hurried,
           slices_total, differ);
    for (int k = 0; k < 8; k++)
        if (kinds[k]) printf(" %s %ld;", phase_name(k), kinds[k]);
    printf("\n");
    CHECK_EQ_INT(differ, 0);
    CHECK(slices_total >= decisions);   /* jede Suche hatte mindestens zwei Scheiben */
    free(a);
    free(b);
}

int main(void) {
    RUN(search_answers_are_legal_for_all_eight_decision_kinds);
    RUN(search_is_deterministic_for_any_thread_count);
    RUN(search_wins_with_the_only_winning_card_when_a_trick_is_needed);
    RUN(search_plays_the_fool_instead_of_the_wizard_when_the_bid_is_met);
    RUN(search_uses_the_bomb_to_destroy_an_unwanted_trick);
    RUN(search_chooses_the_trump_suit_of_its_strong_hand);
    RUN(search_bids_follow_hand_strength_and_report_trick_distribution);
    RUN(search_respects_the_house_rule_in_bids);
    RUN(search_decides_immediately_when_only_one_action_is_legal);
    RUN(search_time_budget_is_respected);
    RUN(search_racing_keeps_the_choice_and_drops_losers);
    RUN(search_options_run_and_stay_legal);
    RUN(search_bot_chooses_legal_actions_through_the_registry);
    RUN(realistic_rollout_bids_equal_the_real_heuristic_bid);
    RUN(ismcts_finds_the_same_plausible_moves);
    RUN(ismcts_is_deterministic_and_legal_in_all_phases);
    RUN(search_in_slices_is_bit_identical_with_a_fixed_number_of_worlds);
    return test_report();
}
