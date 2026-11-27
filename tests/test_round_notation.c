/* Aktions- und Hand-Notation für den Regelkern (ergänzt N-01 … N-07). */
#include "bots/random_policy.h"
#include "helpers.h"

TEST(action_roundtrip_over_random_play, "N-05/N-07/R-31") {
    Rng rng;
    rng_seed(&rng, 3);
    for (int i = 0; i < 300; i++) {
        RuleConfig cfg = rule_config_default(3 + i % 4);
        RoundState s;
        round_init(&s, &cfg, 1 + i % 8, i % cfg.players, &rng);
        while (!round_is_over(&s)) {
            Action legal[MAX_LEGAL_ACTIONS];
            int n = round_legal_actions(&s, legal);
            for (int k = 0; k < n; k++) {
                char buf[16];
                Action back;
                CHECK_EQ_INT(notation_format_action(legal[k], buf, sizeof buf), NOTE_OK);
                CHECK_EQ_INT(notation_parse_action(&s, buf, &back), NOTE_OK);
                CHECK(action_equal(action_canonical(back), legal[k]));
            }
            round_apply(&s, legal[rng_below(&rng, (uint64_t)n)]);
        }
    }
}

TEST(action_parse_errors, "N-06") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 2, "g1 g2 | b1 JO | y1 y2 | r1 r2", "b7");
    Action a;
    CHECK_EQ_INT(notation_parse_action(&s, "", &a), NOTE_ERR_EMPTY);
    CHECK_EQ_INT(notation_parse_action(&s, "JO", &a), NOTE_ERR_BAD_SUFFIX); /* Farbe fehlt */
    CHECK_EQ_INT(notation_parse_action(&s, "GW", &a), NOTE_ERR_BAD_SUFFIX);
    CHECK_EQ_INT(notation_parse_action(&s, "xx", &a), NOTE_ERR_UNKNOWN);
    CHECK_EQ_INT(notation_parse_action(NULL, "b1", &a), NOTE_ERR_NULL);
    CHECK_EQ_INT(notation_parse_action(&s, "+1", &a), NOTE_ERR_UNKNOWN); /* falsche Phase */
    CHECK_EQ_INT(notation_parse_action(&s, "JO:r", &a), NOTE_OK);
    CHECK_EQ_INT(a.type, ACT_PLAY);
    CHECK_EQ_INT(a.card, CARD_JUGGLER);
    CHECK_EQ_INT(a.arg, SUIT_RED);
}

TEST(action_parse_per_phase, "N-05") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | b1 b2 | y1 y2 | r1 r2", "W");
    Action a;
    CHECK_EQ_INT(notation_parse_action(&s, "Y", &a), NOTE_OK);
    CHECK_EQ_INT(a.arg, SUIT_YELLOW);
    CHECK_EQ_INT(notation_parse_action(&s, "none", &a), NOTE_OK);
    CHECK_EQ_INT(a.arg, TRUMP_ARG_NONE);
    CHECK_EQ_INT(notation_parse_action(&s, "q", &a), NOTE_ERR_UNKNOWN);
    act(&s, "b");
    CHECK_EQ_INT(notation_parse_action(&s, "2", &a), NOTE_OK);
    CHECK_EQ_INT(a.type, ACT_BID);
    CHECK_EQ_INT(notation_parse_action(&s, "21", &a), NOTE_ERR_BAD_VALUE);
    CHECK_EQ_INT(notation_parse_action(&s, "-1", &a), NOTE_ERR_BAD_VALUE);
}

TEST(setup_notation_errors, "N-06") {
    RoundState s;
    RuleConfig cfg = cfg_std();
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | b1 | y1 | r1", "b7"), SETUP_OK);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | b1 | y1", "b7"), SETUP_ERR_NOTATION);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | b1 | y1 | r1 | b2", "b7"), SETUP_ERR_NOTATION);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | b1 | y1 | zz", "b7"), SETUP_ERR_NOTATION);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | b1 | y1 | JO:r", "b7"), SETUP_ERR_NOTATION);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | g1 | y1 | r1", "b7"), SETUP_ERR_HANDS);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | b1 | y1 | r1", "g1"), SETUP_ERR_TRUMP);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "g1 | b1 | y1 | r1", "b0"), SETUP_ERR_NOTATION);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 2, 0, "g1 | b1 | y1 | r1", "b7"), SETUP_ERR_HANDS);
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, "W | W | W | W", "W"), SETUP_ERR_TRUMP); /* fünfter Zauberer */
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 1, 0, NULL, "b7"), SETUP_ERR_NULL);
}

TEST(setup_notation_copies_of_wizards_and_jesters, "N-03") {
    RoundState s;
    RuleConfig cfg = cfg_std();
    CHECK_EQ_INT(round_setup_notation(&s, &cfg, 2, 0, "W N | W N | W N | W N", "b7"), SETUP_OK);
    for (int p = 0; p < 4; p++) {
        CHECK_EQ_INT(cs_count(s.hands[p] & (((CardSet)0xF) << CARD_WIZARD_FIRST)), 1);
        CHECK_EQ_INT(cs_count(s.hands[p] & (((CardSet)0xF) << CARD_JESTER_FIRST)), 1);
    }
}

TEST(round_print_smoke, "N-07") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | JO b1 b2 | y3 r1 r2 | y8 r5 r6", "b7");
    act(&s, "JO:y");
    FILE *f = tmpfile();
    CHECK(f != NULL);
    if (f) {
        round_print(&s, f);
        char buf[2048] = {0};
        rewind(f);
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        buf[n] = '\0';
        fclose(f);
        CHECK(strstr(buf, "JO:y") != NULL);
        CHECK(strstr(buf, "Runde 3") != NULL);
        CHECK(strstr(buf, "PLAY") != NULL);
    }
}

int main(void) {
    RUN(action_roundtrip_over_random_play);
    RUN(action_parse_errors);
    RUN(action_parse_per_phase);
    RUN(setup_notation_errors);
    RUN(setup_notation_copies_of_wizards_and_jesters);
    RUN(round_print_smoke);
    return test_report();
}
