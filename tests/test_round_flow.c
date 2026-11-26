/* Trumpbestimmung, Ansage, Wertung, Rundenablauf, Spielstand (R-03 … R-11, R-28 … R-30). */
#include "bots/random_policy.h"
#include "core/eventlog.h"
#include "core/game.h"
#include "helpers.h"

TEST(trump_determination_table, "R-07/R-08") {
    struct { const char *card; int expect_phase; int expect_trump; } t[] = {
        {"r4", PHASE_BIDDING, SUIT_RED},
        {"b13", PHASE_BIDDING, SUIT_BLUE},
        {"N", PHASE_BIDDING, SUIT_NONE},
        {"F", PHASE_BIDDING, SUIT_NONE},
        {"B", PHASE_BIDDING, SUIT_NONE},
        {"W", PHASE_TRUMP_CHOICE, SUIT_NONE},
        {"D", PHASE_TRUMP_CHOICE, SUIT_NONE},
        {"WW", PHASE_TRUMP_CHOICE, SUIT_NONE},
        {"JO", PHASE_TRUMP_CHOICE, SUIT_NONE},
        {"WO", PHASE_TRUMP_CHOICE, SUIT_NONE},
        {"GW", PHASE_TRUMP_CHOICE, SUIT_NONE},
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        RoundState s;
        setup_round(&s, cfg_std(), 3, 1, 1, "y1 | y2 | y3", t[i].card);
        if (s.phase != t[i].expect_phase || s.trump != t[i].expect_trump) {
            TEST_FAIL_AT("Trumpfkarte %s: Phase %s, Trumpf %d", t[i].card, phase_name(s.phase), s.trump);
            continue;
        }
        test_checks_total++;
        if (s.phase == PHASE_TRUMP_CHOICE) {
            CHECK_EQ_INT(s.current, 1); /* der Geber wählt */
            Action legal[MAX_LEGAL_ACTIONS];
            CHECK_EQ_INT(round_legal_actions(&s, legal), 4); /* A-01: nur Farben */
            CHECK_ILLEGAL(&s, "none");
            act(&s, "g");
            CHECK_EQ_INT(s.trump, SUIT_GREEN);
            CHECK_EQ_INT(s.phase, PHASE_BIDDING);
        }
        CHECK_EQ_INT(s.current, 2); /* Ansage beginnt links vom Geber (R-05) */
    }
}

TEST(a01_dealer_may_pick_no_trump, "R-08/A-01") {
    RuleConfig cfg = cfg_std();
    cfg.dealer_may_pick_no_trump = true;
    RoundState s;
    setup_round(&s, cfg, 3, 1, 1, "y1 | y2 | y3", "W");
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 5);
    act(&s, "none");
    CHECK_EQ_INT(s.trump, SUIT_NONE);
}

TEST(house_rule_last_bidder, "R-11") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | b1 b2 b3 | y1 y2 y3 | r1 r2 r3", "b7");
    acts(&s, "1 1 0");
    CHECK_EQ_INT(s.current, 0);
    CHECK_LEGAL(&s, "0");
    CHECK_ILLEGAL(&s, "1"); /* Summe wäre 3 = r */
    CHECK_LEGAL(&s, "2");
    CHECK_LEGAL(&s, "3");
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 3);
}

TEST(house_rule_only_binds_last_bidder, "R-11") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | b1 b2 b3 | y1 y2 y3 | r1 r2 r3", "b7");
    acts(&s, "1 1");
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 4); /* P3 ist nicht der Letzte */
    act(&s, "1");
    CHECK_ILLEGAL(&s, "0"); /* P0 ist letzter: 3 − 3 = 0 verboten */
}

TEST(house_rule_not_binding_when_out_of_range, "R-11") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | b1 b2 b3 | y1 y2 y3 | r1 r2 r3", "b7");
    acts(&s, "3 3 0"); /* r − Summe = −3 */
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 4);
}

TEST(house_rule_round_one, "R-11") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 1, "g1 | b1 | y1 | r1", "b7");
    acts(&s, "0 0 0");
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 1); /* nur 0, nicht 1 */
    CHECK_ILLEGAL(&s, "1");
}

TEST(house_rule_off, "R-11") {
    RuleConfig cfg = cfg_std();
    cfg.house_rule = false;
    RoundState s;
    setup_round(&s, cfg, 4, 0, 3, "g1 g2 g3 | b1 b2 b3 | y1 y2 y3 | r1 r2 r3", "b7");
    acts(&s, "1 1 0");
    CHECK_LEGAL(&s, "1");
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 4);
}

TEST(bidding_range_is_zero_to_round, "R-10") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | b1 b2 | y1 y2 | r1 r2", "b7");
    CHECK_LEGAL(&s, "0");
    CHECK_LEGAL(&s, "2");
    CHECK_ILLEGAL(&s, "3");
    CHECK_EQ_INT(s.current, 1); /* links vom Geber */
    act(&s, "1");
    CHECK_EQ_INT(s.current, 2);
}

TEST(scoring, "R-28/R-29") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | b1 b2 b3 | y1 y2 y3 | r1 r2 r3", "b7");
    static const struct { int bid, won, pts; } c[] = {
        {2, 2, 40}, {3, 3, 50}, {1, 1, 30}, {0, 0, 20}, /* richtig: 20 + 10 je Stich */
        {1, 3, -20}, {0, 1, -10},                       /* zu viele Stiche */
        {3, 1, -20}, {2, 0, -20},                       /* zu wenige Stiche */
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        s.bids[0] = (int8_t)c[i].bid;
        s.tricks_won[0] = (uint8_t)c[i].won;
        int sc[MAX_PLAYERS];
        round_scores(&s, sc);
        CHECK_EQ_INT(sc[0], c[i].pts);
    }
}

TEST(scoring_played_round, "R-28/R-29") {
    RoundState s;
    setup_round(&s, cfg_std(), 3, 0, 2, "y3 g2 | y9 y1 | y4 r2", "b7");
    acts(&s, "0 1 0"); /* P1 0, P2 1, P0 0; als Letzter darf P0 nicht 1 sagen (Summe = r) */
    acts(&s, "y9 y4 y3 y1 r2 g2");
    CHECK(round_is_over(&s));
    /* Stich 1: Gelb 9 (P1). Stich 2: P1 eröffnet y1; r2 und g2 sind Fehlfarben (Trumpf ist Blau) → y1 gewinnt. */
    CHECK_EQ_INT(s.tricks_won[1], 2);
    int sc[MAX_PLAYERS];
    round_scores(&s, sc);
    CHECK_EQ_INT(sc[1], -20); /* Ansage 0, 2 Stiche */
    CHECK_EQ_INT(sc[2], -10); /* Ansage 1, 0 Stiche */
    CHECK_EQ_INT(sc[0], 20);  /* Ansage 0, 0 Stiche */
}

TEST(rounds_per_player_count, "R-03") {
    CHECK_EQ_INT(rounds_for_players(3), 20);
    CHECK_EQ_INT(rounds_for_players(4), 15);
    CHECK_EQ_INT(rounds_for_players(5), 12);
    CHECK_EQ_INT(rounds_for_players(6), 10);
    CHECK_EQ_INT(rounds_for_players(2), 0);
    CHECK_EQ_INT(rounds_for_players(7), 0);
}

TEST(deal_every_round_has_trump_card, "R-04/R-05/R-06") {
    Rng rng;
    rng_seed(&rng, 7);
    for (int n = MIN_PLAYERS; n <= MAX_PLAYERS; n++) {
        RuleConfig cfg = rule_config_default(n);
        for (int r = 1; r <= rounds_for_players(n); r++) {
            for (int dealer = 0; dealer < n; dealer++) {
                RoundState s;
                CHECK_EQ_INT(round_init(&s, &cfg, r, dealer, &rng), SETUP_OK);
                for (int p = 0; p < n; p++) CHECK_EQ_INT(cs_count(s.hands[p]), r);
                /* Aufgedeckte Karte liegt immer (R-06): mindestens 7 Karten im Stapel inkl. Trumpfkarte. */
                CHECK(card_is_valid(s.trump_card));
                CHECK(cs_count(s.stack) + 1 >= 7);                      /* R-06 */
                CHECK_EQ_INT(cs_count(s.stack), NUM_CARDS - 1 - n * r); /* Rest ohne Trumpfkarte */
                CHECK(round_validate(&s) == NULL);
            }
        }
    }
}

TEST(first_bidder_and_leader_left_of_dealer, "R-05/R-12") {
    Rng rng;
    rng_seed(&rng, 11);
    for (int n = MIN_PLAYERS; n <= MAX_PLAYERS; n++)
        for (int dealer = 0; dealer < n; dealer++) {
            RuleConfig cfg = rule_config_default(n);
            RoundState s;
            CHECK_EQ_INT(round_init(&s, &cfg, 3, dealer, &rng), SETUP_OK);
            bool saw_bidding = false, saw_play = false;
            while (!round_is_over(&s)) {
                if (s.phase == PHASE_TRUMP_CHOICE) CHECK_EQ_INT(s.current, dealer);
                if (s.phase == PHASE_BIDDING && s.bids_made == 0 && !saw_bidding) {
                    saw_bidding = true;
                    CHECK_EQ_INT(s.current, (dealer + 1) % n);
                }
                if (s.phase == PHASE_PLAY && s.tricks_played == 0 && s.trick_len == 0 && !saw_play) {
                    saw_play = true;
                    CHECK_EQ_INT(s.current, (dealer + 1) % n);
                    CHECK_EQ_INT(s.leader, (dealer + 1) % n);
                }
                round_apply(&s, random_policy(&s, &rng));
            }
            CHECK(saw_bidding && saw_play);
        }
}

TEST(dealer_rotates_and_game_length, "R-03/R-05/R-30") {
    Rng rng;
    for (int n = MIN_PLAYERS; n <= MAX_PLAYERS; n++) {
        rng_seed(&rng, 100 + n);
        RuleConfig cfg = rule_config_default(n);
        GameState g;
        CHECK_EQ_INT(game_init(&g, &cfg, n - 1), SETUP_OK);
        CHECK_EQ_INT(g.rounds_total, rounds_for_players(n));
        int expect_dealer = n - 1, total[MAX_PLAYERS] = {0};
        for (int i = 0; i < rounds_for_players(n); i++) {
            CHECK(!game_is_over(&g));
            CHECK_EQ_INT(g.dealer, expect_dealer);
            RoundState r;
            CHECK_EQ_INT(game_start_round(&g, &r, &rng), SETUP_OK);
            CHECK_EQ_INT(r.round, i + 1);
            CHECK_EQ_INT(r.dealer, expect_dealer);
            random_play_round(&r, &rng);
            int sc[MAX_PLAYERS];
            round_scores(&r, sc);
            for (int p = 0; p < n; p++) total[p] += sc[p];
            game_finish_round(&g, &r);
            expect_dealer = (expect_dealer + 1) % n;
        }
        CHECK(game_is_over(&g));
        for (int p = 0; p < n; p++) CHECK_EQ_INT(g.points[p], total[p]);
        RoundState dummy;
        CHECK_EQ_INT(game_start_round(&g, &dummy, &rng), SETUP_ERR_ROUND);
    }
}

TEST(game_winner_ties, "R-30") {
    GameState g;
    RuleConfig cfg = rule_config_default(4);
    CHECK_EQ_INT(game_init(&g, &cfg, 0), SETUP_OK);
    g.points[0] = 100; g.points[1] = 120; g.points[2] = 120; g.points[3] = -10;
    CHECK_EQ_INT(game_winner_mask(&g), 0x6);
    g.points[2] = 110;
    CHECK_EQ_INT(game_winner_mask(&g), 0x2);
}

TEST(game_is_deterministic_per_seed, "R-04") {
    for (int n = MIN_PLAYERS; n <= MAX_PLAYERS; n++) {
        RuleConfig cfg = rule_config_default(n);
        GameState a, b;
        Rng ra, rb;
        rng_seed(&ra, 99);
        rng_seed(&rb, 99);
        game_init(&a, &cfg, 0);
        game_init(&b, &cfg, 0);
        random_play_game(&a, &ra);
        random_play_game(&b, &rb);
        for (int p = 0; p < n; p++) CHECK_EQ_INT(a.points[p], b.points[p]);
        CHECK(game_is_over(&a));
    }
}

TEST(setup_rejects_invalid_input, "R-03/R-04") {
    RoundState s;
    Rng rng;
    rng_seed(&rng, 1);
    RuleConfig cfg = rule_config_default(4);
    CHECK_EQ_INT(round_init(&s, &cfg, 0, 0, &rng), SETUP_ERR_ROUND);
    CHECK_EQ_INT(round_init(&s, &cfg, 16, 0, &rng), SETUP_ERR_ROUND);
    CHECK_EQ_INT(round_init(&s, &cfg, 1, 4, &rng), SETUP_ERR_DEALER);
    cfg.players = 2;
    CHECK_EQ_INT(round_init(&s, &cfg, 1, 0, &rng), SETUP_ERR_PLAYERS);
    cfg.players = 7;
    CHECK_EQ_INT(round_init(&s, &cfg, 1, 0, &rng), SETUP_ERR_PLAYERS);
    CHECK_EQ_INT(round_init(NULL, &cfg, 1, 0, &rng), SETUP_ERR_NULL);
    /* Hände: falsche Größe, doppelte Karten, fremde Karten. */
    cfg = rule_config_default(3);
    CardSet h[3] = {cs_single(0), cs_single(1), cs_single(2)};
    CHECK_EQ_INT(round_setup(&s, &cfg, 2, 0, h, 10), SETUP_ERR_HANDS);
    h[1] = cs_single(0);
    CHECK_EQ_INT(round_setup(&s, &cfg, 1, 0, h, 10), SETUP_ERR_HANDS);
    h[1] = cs_single(1);
    CHECK_EQ_INT(round_setup(&s, &cfg, 1, 0, h, 0), SETUP_ERR_TRUMP); /* Trumpfkarte liegt auf der Hand */
    CHECK_EQ_INT(round_setup(&s, &cfg, 1, 0, h, CARD_NONE), SETUP_ERR_TRUMP); /* Stapel nicht leer */
    cfg.special_mask = 0x00;
    h[2] = cs_single(CARD_DRAGON);
    CHECK_EQ_INT(round_setup(&s, &cfg, 1, 0, h, 10), SETUP_ERR_HANDS); /* Drache nicht im Spiel */
}

TEST(special_mask_removes_cards, "R-01") {
    /* Ohne Sonderkarten: 60 Karten, in der Runde mit 60 ausgeteilten Karten bleibt kein Stapel (kein Trumpf). */
    RuleConfig cfg = rule_config_default(3);
    cfg.special_mask = 0;
    CHECK_EQ_INT(cs_count(rule_deck(&cfg)), 60);
    Rng rng;
    rng_seed(&rng, 5);
    RoundState s;
    CHECK_EQ_INT(round_init(&s, &cfg, 20, 0, &rng), SETUP_OK);
    CHECK_EQ_INT(s.trump_card, CARD_NONE);
    CHECK_EQ_INT(s.phase, PHASE_BIDDING);
    CHECK_EQ_INT(s.trump, SUIT_NONE);
    CHECK(round_validate(&s) == NULL);
    for (int i = 0; i < 200; i++) {
        round_init(&s, &cfg, 1 + i % 20, i % 3, &rng);
        while (!round_is_over(&s)) round_apply(&s, random_policy(&s, &rng));
        CHECK_EQ_INT(s.bomb_tricks, 0);
        CHECK_EQ_INT(s.tricks_won[0] + s.tricks_won[1] + s.tricks_won[2], s.round);
    }
}

TEST(event_log_collects_events, "R-31") {
    Rng rng;
    rng_seed(&rng, 21);
    for (int i = 0; i < 50; i++) {
        RuleConfig cfg = rule_config_default(3 + i % 4);
        RoundState s;
        round_init(&s, &cfg, 1 + i % rounds_for_players(cfg.players), 0, &rng);
        EventLog log;
        eventlog_clear(&log);
        int actions = 0, tricks = 0;
        while (!round_is_over(&s)) {
            eventlog_apply(&log, &s, random_policy(&s, &rng));
            actions++;
        }
        CHECK_EQ_INT(log.n, actions);
        CHECK(!log.overflow);
        int bombs = 0, passes = 0, clouds = 0;
        for (int k = 0; k < log.n; k++) {
            const RoundEvent *e = &log.ev[k];
            if (e->trick_done) {
                tricks++;
                if (e->trick_bombed) bombs++;
                CHECK(e->trick_winner < cfg.players);
            }
            if (e->pass_done) passes++;
            if (e->action.type == ACT_CLOUD) clouds++;
        }
        CHECK_EQ_INT(tricks, s.tricks_played);
        CHECK_EQ_INT(bombs, s.bomb_tricks);
        CHECK(passes <= 1 && clouds <= 1);
    }
}

int main(void) {
    RUN(trump_determination_table);
    RUN(a01_dealer_may_pick_no_trump);
    RUN(house_rule_last_bidder);
    RUN(house_rule_only_binds_last_bidder);
    RUN(house_rule_not_binding_when_out_of_range);
    RUN(house_rule_round_one);
    RUN(house_rule_off);
    RUN(bidding_range_is_zero_to_round);
    RUN(scoring);
    RUN(scoring_played_round);
    RUN(rounds_per_player_count);
    RUN(deal_every_round_has_trump_card);
    RUN(first_bidder_and_leader_left_of_dealer);
    RUN(dealer_rotates_and_game_length);
    RUN(game_winner_ties);
    RUN(game_is_deterministic_per_seed);
    RUN(setup_rejects_invalid_input);
    RUN(special_mask_removes_cards);
    RUN(event_log_collects_events);
    return test_report();
}
