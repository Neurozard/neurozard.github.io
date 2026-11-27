/* Bedienpflicht und Eröffnung (R-13 … R-18). 4 Spieler, Geber 0: Reihenfolge P1, P2, P3, P0. */
#include "helpers.h"

typedef struct { const char *play; const char *hand; } Variant;

TEST(follow_suit_required, "R-14") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 2, "b3 N | y5 b2 | y9 r3 | r1 W", "g7");
    act(&s, "y5");
    CHECK_ILLEGAL(&s, "r3"); /* Farbe vorhanden: bedienen */
    CHECK_LEGAL(&s, "y9");
    act(&s, "y9");
    /* P3 hat kein Gelb: frei */
    CHECK_LEGAL(&s, "r1");
    CHECK_LEGAL(&s, "W");
    act(&s, "r1");
    CHECK_LEGAL(&s, "b3");
    CHECK_LEGAL(&s, "N");
}

TEST(follow_suit_free_cards_allowed, "R-15") {
    /* Zauberer, Narr und alle Sonderkarten dürfen trotz Bedienpflicht gespielt werden. */
    static const Variant v[] = {{"W", "W"},     {"N", "N"},     {"D", "D"},       {"F", "F"},
                                {"B", "B"},     {"JO:y", "JO"}, {"WO:y", "WO"},   {"GW:W", "GW"},
                                {"GW:N", "GW"}};
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
        char p2[64], hands[256];
        snprintf(p2, sizeof p2, "y9 r4 %s", v[i].hand);
        snprintf(hands, sizeof hands, "b3 r2 r6 | y5 b2 b4 | %s | y2 g4 g5", p2);
        RoundState s;
        setup_play(&s, cfg_std(), 4, 0, 3, hands, "g7");
        act(&s, "y5");
        CHECK_LEGAL(&s, v[i].play);
        CHECK_LEGAL(&s, "y9");
        CHECK_ILLEGAL(&s, "r4");
    }
}

TEST(follow_suit_none_means_free, "R-14") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "b3 r2 r6 | y5 b2 b4 | r4 b6 b7 | y2 g4 g5", "g1");
    act(&s, "y5");
    CHECK_LEGAL(&s, "r4");
    CHECK_LEGAL(&s, "b6");
    CHECK_LEGAL(&s, "b7");
}

TEST(trump_suit_gets_no_special_obligation, "R-14") {
    /* Trumpf wird nicht bevorzugt bedient: wer die Stichfarbe hat, muss diese bedienen, auch wenn Trumpf. */
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "b3 r2 r6 | y5 b2 b4 | y9 g4 g5 | y2 g6 g8", "g1");
    act(&s, "y5");
    CHECK_ILLEGAL(&s, "g4");
    CHECK_ILLEGAL(&s, "g5");
    CHECK_LEGAL(&s, "y9");
}

TEST(wizard_like_lead_frees_trick, "R-17") {
    static const Variant v[] = {{"W", "W"}, {"D", "D"}, {"B", "B"}, {"GW:W", "GW"}};
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
        char hands[256];
        snprintf(hands, sizeof hands, "g1 g2 g3 | %s b1 b2 | y3 r1 r2 | y8 r5 r6", v[i].hand);
        RoundState s;
        setup_play(&s, cfg_std(), 4, 0, 3, hands, "g7");
        act(&s, v[i].play);
        act(&s, "y3"); /* Farbkarte im freien Stich: bestimmt die Farbe nur für die Gewinnermittlung */
        CHECK_EQ_INT(s.trick_suit, SUIT_YELLOW);
        CHECK_LEGAL(&s, "y8");
        CHECK_LEGAL(&s, "r5"); /* trotz Gelb auf der Hand */
        CHECK_LEGAL(&s, "r6");
    }
}

TEST(jester_like_lead_next_number_sets_suit, "R-17") {
    static const Variant v[] = {{"N", "N"}, {"F", "F"}, {"GW:N", "GW"}};
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
        char hands[256];
        snprintf(hands, sizeof hands, "g1 g2 g3 | %s b1 b2 | y3 r1 r2 | y8 r5 r6", v[i].hand);
        RoundState s;
        setup_play(&s, cfg_std(), 4, 0, 3, hands, "g7");
        act(&s, v[i].play);
        CHECK_EQ_INT(s.trick_suit, SUIT_NONE);
        CHECK_LEGAL(&s, "y3"); /* noch keine Farbe: alles frei */
        CHECK_LEGAL(&s, "r1");
        CHECK_LEGAL(&s, "r2");
        act(&s, "y3");
        CHECK_EQ_INT(s.trick_suit, SUIT_YELLOW);
        CHECK_LEGAL(&s, "y8");
        CHECK_ILLEGAL(&s, "r5");
        CHECK_ILLEGAL(&s, "r6");
    }
}

TEST(several_jesters_in_a_row, "R-17") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "g1 g2 r7 | N b1 b2 | N y3 r1 | y8 r5 r6", "g7");
    act(&s, "N");
    act(&s, "N");
    CHECK_EQ_INT(s.trick_suit, SUIT_NONE);
    CHECK_LEGAL(&s, "y8");
    CHECK_LEGAL(&s, "r5");
    CHECK_LEGAL(&s, "r6");
    act(&s, "r5");
    CHECK_EQ_INT(s.trick_suit, SUIT_RED);
    /* P0 hat Rot 7: muss bedienen */
    CHECK_LEGAL(&s, "r7");
    CHECK_ILLEGAL(&s, "g1");
    CHECK_ILLEGAL(&s, "g2");
}

TEST(wizard_after_jester_before_color_frees_trick, "R-17/O-01") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "y1 g2 g3 | N b1 b2 | W y3 r1 | y8 r5 r6", "g7");
    act(&s, "N");
    act(&s, "W");
    act(&s, "y8"); /* Farbkarte bestimmt die Farbe, der Stich bleibt frei */
    CHECK_EQ_INT(s.trick_suit, SUIT_YELLOW);
    CHECK(s.trick_free);
    CHECK_LEGAL(&s, "y1");
    CHECK_LEGAL(&s, "g2"); /* trotz Gelb auf der Hand */
}

TEST(wizard_after_color_keeps_obligation, "R-17/O-01") {
    /* Liegt schon eine Farbkarte, ändert ein späterer Zauberer nichts. */
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "y1 g2 g3 | N b1 b2 | y3 r1 r2 | W y8 r5", "g7");
    act(&s, "N");
    act(&s, "y3");
    act(&s, "W");
    CHECK(!s.trick_free);
    CHECK_LEGAL(&s, "y1");
    CHECK_ILLEGAL(&s, "g2");
    CHECK_ILLEGAL(&s, "g3");
}

TEST(juggler_cloud_lead_demands_called_suit, "R-17") {
    static const Variant v[] = {{"JO:r", "JO"}, {"WO:r", "WO"}};
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
        char hands[256];
        snprintf(hands, sizeof hands, "g1 g2 g3 | %s b1 b3 | r2 y3 b4 | y8 g5 g6", v[i].hand);
        RoundState s;
        setup_play(&s, cfg_std(), 4, 0, 3, hands, "g7");
        act(&s, v[i].play);
        CHECK_EQ_INT(s.trick_suit, SUIT_RED);
        CHECK_LEGAL(&s, "r2");
        CHECK_ILLEGAL(&s, "y3");
        CHECK_ILLEGAL(&s, "b4");
        act(&s, "r2");
        CHECK_LEGAL(&s, "y8"); /* P3 hat kein Rot */
        CHECK_LEGAL(&s, "g5");
    }
}

TEST(juggler_cloud_on_hand_do_not_oblige, "R-14/O-04") {
    /* Jongleur/Wolke auf der Hand lösen keine Bedienpflicht aus; ohne Zahlenkarte der Farbe ist alles frei. */
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | y5 b1 b2 | JO WO b4 | y8 g5 g6", "g7");
    act(&s, "y5");
    CHECK_LEGAL(&s, "b4"); /* kein Gelb als Zahlenkarte */
    CHECK_LEGAL(&s, "JO:r");
    CHECK_LEGAL(&s, "WO:b");
}

TEST(played_juggler_sets_trick_suit_for_followers, "R-13") {
    /* Ein Jongleur nach einem Narren legt die Farbe fest. */
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | N b1 b2 | JO y3 r1 | y8 g5 g6", "g7");
    act(&s, "N");
    act(&s, "JO:g");
    CHECK_EQ_INT(s.trick_suit, SUIT_GREEN);
    CHECK_LEGAL(&s, "g5");
    CHECK_ILLEGAL(&s, "y8");
}

TEST(a02_juggler_cloud_suit_choice, "R-16/A-02") {
    RuleConfig cfg = cfg_std();
    RoundState s;
    /* Default: jede Farbe, auch bei Bedienpflicht. */
    setup_play(&s, cfg, 4, 0, 3, "b3 r2 r6 | y5 b2 b4 | y9 r4 JO | y2 g4 g5", "g7");
    act(&s, "y5");
    for (const char *t = "JO:b"; ; ) { CHECK_LEGAL(&s, t); break; }
    CHECK_LEGAL(&s, "JO:r");
    CHECK_LEGAL(&s, "JO:g");
    CHECK_LEGAL(&s, "JO:y");
    /* Gegenvariante: bei Bedienpflicht nur die Stichfarbe. */
    cfg.cloud_suit_any = false;
    setup_play(&s, cfg, 4, 0, 3, "b3 r2 r6 | y5 b2 b4 | y9 r4 JO | y2 g4 g5", "g7");
    act(&s, "y5");
    CHECK_ILLEGAL(&s, "JO:b");
    CHECK_ILLEGAL(&s, "JO:r");
    CHECK_LEGAL(&s, "JO:y");
    /* … aber ohne Bedienpflicht (hier: Eröffnung) jede Farbe. */
    setup_play(&s, cfg, 4, 0, 3, "b3 r2 r6 | JO b2 b4 | y9 r4 y5 | y2 g4 g5", "g7");
    CHECK_LEGAL(&s, "JO:b");
    CHECK_LEGAL(&s, "JO:g");
}

TEST(gw_two_sides, "R-18") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "b3 r2 r6 | GW b2 b4 | y9 r4 y5 | y2 g4 g5", "g7");
    CHECK_LEGAL(&s, "GW:W");
    CHECK_LEGAL(&s, "GW:N");
    CHECK_ILLEGAL(&s, "GW:Q");
}

TEST(a05_bomb_lead_free_by_default, "R-17/A-05") {
    RuleConfig cfg = cfg_std();
    RoundState s;
    setup_play(&s, cfg, 4, 0, 3, "y1 g2 g3 | B b1 b2 | y3 r1 r2 | y8 r5 r6", "g7");
    act(&s, "B");
    act(&s, "y3");
    CHECK_EQ_INT(s.trick_suit, SUIT_YELLOW); /* bestimmt die Farbe für die Gewinnermittlung */
    CHECK(s.trick_free);
    CHECK_LEGAL(&s, "r5"); /* keine Bedienpflicht */
    /* Gegenvariante: Bombe wirkt wie ein Narr, Bedienpflicht nach der ersten Farbkarte. */
    cfg.bomb_lead_binds_suit = true;
    setup_play(&s, cfg, 4, 0, 3, "y1 g2 g3 | B b1 b2 | y3 r1 r2 | y8 r5 r6", "g7");
    act(&s, "B");
    CHECK_LEGAL(&s, "r1"); /* vor der ersten Farbkarte frei */
    act(&s, "y3");
    CHECK(!s.trick_free);
    CHECK_ILLEGAL(&s, "r5");
    CHECK_LEGAL(&s, "y8");
}

TEST(legal_actions_sorted_unique_within_bound, "R-31") {
    /* Größte Handlungsmenge: 3 Spieler, Runde 20, Jongleur + Wolke + Gestaltwandler + 17 Zahlenkarten. */
    RuleConfig cfg = rule_config_default(3);
    CardSet h[3] = {0};
    for (int c = 0; c < 17; c++) h[0] = cs_add(h[0], (Card)c);
    h[0] = cs_add(cs_add(cs_add(h[0], CARD_JUGGLER), CARD_CLOUD), CARD_SHAPESHIFTER);
    CardSet rest = CARDSET_ALL & ~h[0];
    rest = cs_remove(rest, CARD_WEREWOLF);
    int k = 0;
    Card c;
    CS_FOREACH(c, rest) {
        if (k < 20) h[1] = cs_add(h[1], c);
        else if (k < 40) h[2] = cs_add(h[2], c);
        k++;
    }
    /* h[0] ist 20 Karten groß; Spieler 0 beginnt nach Geber 2. Werwolf liegt aufgedeckt. */
    RoundState s;
    CHECK_EQ_INT(round_setup(&s, &cfg, 20, 2, h, CARD_WEREWOLF), SETUP_OK);
    CHECK_EQ_INT(s.phase, PHASE_TRUMP_CHOICE);
    act(&s, "b");
    bid_zero(&s);
    Action legal[MAX_LEGAL_ACTIONS];
    int n = round_legal_actions(&s, legal);
    CHECK_EQ_INT(n, 17 + 4 + 4 + 2);
    CHECK(n <= MAX_LEGAL_ACTIONS);
    for (int i = 1; i < n; i++) CHECK(action_to_index(legal[i - 1]) < action_to_index(legal[i]));
}

int main(void) {
    RUN(follow_suit_required);
    RUN(follow_suit_free_cards_allowed);
    RUN(follow_suit_none_means_free);
    RUN(trump_suit_gets_no_special_obligation);
    RUN(wizard_like_lead_frees_trick);
    RUN(jester_like_lead_next_number_sets_suit);
    RUN(several_jesters_in_a_row);
    RUN(wizard_after_jester_before_color_frees_trick);
    RUN(wizard_after_color_keeps_obligation);
    RUN(juggler_cloud_lead_demands_called_suit);
    RUN(juggler_cloud_on_hand_do_not_oblige);
    RUN(played_juggler_sets_trick_suit_for_followers);
    RUN(a02_juggler_cloud_suit_choice);
    RUN(gw_two_sides);
    RUN(a05_bomb_lead_free_by_default);
    RUN(legal_actions_sorted_unique_within_bound);
    return test_report();
}
