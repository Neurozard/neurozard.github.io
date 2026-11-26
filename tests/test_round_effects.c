/* Effekte nach dem Stich und Werwolf (R-09, R-26, R-27). 4 Spieler, Geber 0: Reihenfolge P1, P2, P3, P0. */
#include "helpers.h"

TEST(juggler_pass_left, "R-26") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | JO b1 b2 | y3 r1 r2 | y8 r5 r6", "b7");
    acts(&s, "JO:y y3 y8 g1"); /* Gelb 8 schlägt Jongleur 7½ → P3 gewinnt */
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK_EQ_INT(s.current, 3); /* Entscheidung der Reihe nach, ab dem nächsten Eröffner */
    CHECK_HAND(&s, 3, "r5 r6");
    CHECK_ILLEGAL(&s, "b1"); /* nur Handkarten */
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 2);
    act(&s, "r5");
    CHECK_EQ_INT(s.current, 0);
    act(&s, "g2");
    act(&s, "b1");
    /* Noch keine Weitergabe: gleichzeitig erst nach der letzten Wahl, keiner sieht die Wahl der anderen. */
    CHECK_HAND(&s, 0, "g2 g3");
    CHECK_HAND(&s, 1, "b1 b2");
    CHECK_HAND(&s, 3, "r5 r6");
    CHECK_EQ_INT(s.current, 2);
    Action a;
    CHECK_EQ_INT(notation_parse_action(&s, "r1", &a), NOTE_OK);
    RoundEvent ev;
    round_apply_ev(&s, a, &ev);
    CHECK(ev.pass_done);
    CHECK_EQ_INT(ev.passed[3], card_make(SUIT_RED, 5));
    CHECK_EQ_INT(ev.passed[0], card_make(SUIT_GREEN, 2));
    CHECK_EQ_INT(ev.passed[1], card_make(SUIT_BLUE, 1));
    CHECK_EQ_INT(ev.passed[2], card_make(SUIT_RED, 1));
    /* Jeder gibt an seinen linken Nachbarn (p → p+1). */
    CHECK_HAND(&s, 0, "g3 r5");
    CHECK_HAND(&s, 1, "b2 g2");
    CHECK_HAND(&s, 2, "r2 b1");
    CHECK_HAND(&s, 3, "r6 r1");
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
    CHECK_EQ_INT(s.current, 3);
    CHECK(round_validate(&s) == NULL);
}

TEST(juggler_last_trick_no_pass, "R-26") {
    RoundState s;
    setup_play(&s, cfg_std(), 3, 0, 1, "g1 | JO | y3", "b7");
    acts(&s, "JO:y y3 g1");
    CHECK(round_is_over(&s));
    CHECK_EQ_INT(s.tricks_won[1], 1);
}

TEST(juggler_with_bomb_still_passes, "R-26/R-25") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 2, "g1 g2 | JO b1 | B r1 | y8 r5", "b7");
    acts(&s, "JO:y B y8 g1");
    CHECK_EQ_INT(s.bomb_tricks, 1);
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK_EQ_INT(s.current, 3); /* y8 hätte gewonnen */
    acts(&s, "r5 g2 b1 r1");
    CHECK_HAND(&s, 0, "r5");
    CHECK_HAND(&s, 1, "g2");
    CHECK_HAND(&s, 2, "b1");
    CHECK_HAND(&s, 3, "r1");
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
}

TEST(juggler_pass_may_be_any_card_incl_specials, "R-26") {
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, "g1 g2 g3 | JO b1 b2 | y3 r1 r2 | y8 W r6", "b7");
    acts(&s, "JO:y y3 y8 g1");
    CHECK_LEGAL(&s, "W");
    CHECK_LEGAL(&s, "r6");
}

static void cloud_setup(RoundState *s, RuleConfig cfg, const char *hands, const char *bids) {
    setup_round(s, cfg, 4, 0, 3, hands, "b7");
    acts(s, bids);
    CHECK_EQ_INT(s->phase, PHASE_PLAY);
}

TEST(cloud_winner_changes_bid, "R-27/O-02") {
    RoundState s;
    /* Wolke von P1 gespielt, Gelb 10 von P3 gewinnt (10 > 9¾): P3 ändert, nicht der Wolke-Spieler. */
    cloud_setup(&s, cfg_std(), "g1 g2 g3 | WO b1 b2 | y3 r1 r2 | y10 r5 r6", "0 0 1 1");
    acts(&s, "WO:y y3 y10 g1");
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.current, 3);
    CHECK_LEGAL(&s, "+1");
    CHECK_LEGAL(&s, "-1");
    act(&s, "-1");
    CHECK_EQ_INT(s.bids[3], 0);
    CHECK_EQ_INT(s.bids[1], 0); /* Wolke-Spieler unverändert */
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
    CHECK_EQ_INT(s.current, 3);
}

TEST(cloud_player_wins_own_cloud, "R-27") {
    RoundState s;
    cloud_setup(&s, cfg_std(), "g1 g2 g3 | WO b1 b2 | y3 r1 r2 | y8 r5 r6", "1 0 0 1");
    acts(&s, "WO:y y3 y8 g1"); /* Wolke 9¾ > Gelb 8 */
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.current, 1);
    act(&s, "-1");
    CHECK_EQ_INT(s.bids[1], 0);
}

TEST(cloud_bid_zero_only_plus, "R-27/X-07") {
    RoundState s;
    cloud_setup(&s, cfg_std(), "g1 g2 g3 | WO b1 b2 | y3 r1 r2 | y10 r5 r6", "1 0 0 1");
    acts(&s, "WO:y y3 y10 g1"); /* Ansagereihenfolge P1,P2,P3,P0 → P3 hat 0 */
    CHECK_EQ_INT(s.bids[3], 0);
    CHECK_LEGAL(&s, "+1");
    CHECK_ILLEGAL(&s, "-1"); /* die Ansage bleibt im Bereich 0 … r */
    act(&s, "+1");
    CHECK_EQ_INT(s.bids[3], 1);
}

TEST(cloud_with_bomb_no_change, "R-27/R-25") {
    RoundState s;
    cloud_setup(&s, cfg_std(), "g1 g2 g3 | WO b1 b2 | B r1 r2 | y8 r5 r6", "1 0 0 1");
    acts(&s, "WO:y B y8 g1");
    CHECK_EQ_INT(s.bomb_tricks, 1);
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
    CHECK_EQ_INT(s.bids[3], 0);
}

TEST(cloud_bid_r_only_minus, "R-27/X-07") {
    RoundState s;
    /* 3 Spieler, Runde 1: P1 y5, P2 WO:y (gewinnt), P0 y3; Ansagen P1 0, P2 1, P0 1 (P0: Summe 1 verboten 0). */
    setup_round(&s, cfg_std(), 3, 0, 1, "y3 | y5 | WO", "b7");
    acts(&s, "0 1 1 y5 WO:y y3");
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.bids[2], 1);
    CHECK_ILLEGAL(&s, "+1"); /* bei Ansage r ist nur −1 möglich */
    CHECK_LEGAL(&s, "-1");
    act(&s, "-1");
    CHECK_EQ_INT(s.bids[2], 0);
}

TEST(cloud_in_last_trick_still_applies, "R-27/R-28") {
    RoundState s;
    setup_play(&s, cfg_std(), 3, 0, 1, "y3 | y5 | WO", "b7");
    acts(&s, "y5 WO:y y3");
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST); /* auch im letzten Stich */
    act(&s, "+1");
    CHECK(round_is_over(&s));
    int sc[MAX_PLAYERS];
    round_scores(&s, sc);
    CHECK_EQ_INT(sc[2], 30); /* geänderte Ansage 1, 1 Stich */
    CHECK_EQ_INT(sc[0], 20);
    CHECK_EQ_INT(sc[1], 20);
}

TEST(a04_house_rule_after_cloud, "R-11/R-27/A-04") {
    RoundState s;
    /* Ansagen 0 0 1 1 (Summe 2, r = 3): +1 für P3 ergäbe Summe 3. */
    cloud_setup(&s, cfg_std(), "g1 g2 g3 | WO b1 b2 | y3 r1 r2 | y10 r5 r6", "0 0 1 1");
    acts(&s, "WO:y y3 y10 g1");
    CHECK_LEGAL(&s, "+1"); /* Default: Hausregel gilt nach der Wolke nicht mehr */
    RuleConfig cfg = cfg_std();
    cfg.cloud_keeps_house_rule = true;
    cloud_setup(&s, cfg, "g1 g2 g3 | WO b1 b2 | y3 r1 r2 | y10 r5 r6", "0 0 1 1");
    acts(&s, "WO:y y3 y10 g1");
    CHECK_ILLEGAL(&s, "+1");
    CHECK_LEGAL(&s, "-1");
}

TEST(juggler_and_cloud_order, "R-26/R-27") {
    /* Jongleur und Wolke im selben Stich; die Reihenfolge ist in RULES.md nicht geregelt (Abschnitt 14). */
    const char *hands = "g1 g2 g3 | JO b1 b2 | WO r1 r2 | y3 r5 r6";
    RoundState s;
    setup_play(&s, cfg_std(), 4, 0, 3, hands, "b7");
    acts(&s, "JO:y WO:y y3 g1"); /* Wolke 9¾ gewinnt → P2 */
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK_EQ_INT(s.current, 2);
    acts(&s, "r1 r5 g2 b1"); /* Reihenfolge P2, P3, P0, P1 */
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.current, 2);
    act(&s, "+1");
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
    RuleConfig cfg = cfg_std();
    cfg.cloud_before_juggler = true;
    setup_play(&s, cfg, 4, 0, 3, hands, "b7");
    acts(&s, "JO:y WO:y y3 g1");
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    act(&s, "+1");
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    acts(&s, "r1 r5 g2 b1"); /* Reihenfolge P2, P3, P0, P1 */
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
}

/* --- Werwolf (R-09) ----------------------------------------------------------- */

TEST(werewolf_swap_and_choice, "R-09") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | b1 b2 | WW y3 | r1 r2", "b5");
    CHECK_EQ_INT(s.phase, PHASE_WEREWOLF_CHOICE);
    CHECK_EQ_INT(s.current, 2);
    CHECK_EQ_INT(s.werewolf_player, 2);
    CHECK_HAND(&s, 2, "y3 b5"); /* Trumpfkarte auf der Hand, Werwolf weg */
    CHECK(cs_contains(s.out, CARD_WEREWOLF));
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(round_legal_actions(&s, legal), 5); /* vier Farben oder „kein Trumpf“ */
    CHECK_LEGAL(&s, "none");
    act(&s, "r");
    CHECK_EQ_INT(s.trump, SUIT_RED); /* Wahl ersetzt Trumpfbestimmung: b5 wäre Blau */
    CHECK_EQ_INT(s.phase, PHASE_BIDDING);
    CHECK_EQ_INT(s.current, 1);
    CHECK(round_validate(&s) == NULL);
}

TEST(werewolf_choose_no_trump, "R-09") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | b1 b2 | WW y3 | r1 r2", "b5");
    act(&s, "none");
    CHECK_EQ_INT(s.trump, SUIT_NONE);
    CHECK_EQ_INT(s.phase, PHASE_BIDDING);
}

TEST(werewolf_replaces_dealer_choice, "R-09/O-03") {
    /* Aufgedeckter Wizard würde die Geberwahl auslösen; der Werwolf-Besitzer (hier der Geber) wählt stattdessen. */
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "WW g1 | b1 b2 | y3 y4 | r1 r2", "W");
    CHECK_EQ_INT(s.phase, PHASE_WEREWOLF_CHOICE);
    CHECK_EQ_INT(s.current, 0);
    CHECK_LEGAL(&s, "none"); /* Geber darf sonst nicht „kein Trumpf“ (A-01), der Werwolf schon */
    act(&s, "g");
    CHECK_EQ_INT(s.phase, PHASE_BIDDING);
    CHECK_EQ_INT(s.trump, SUIT_GREEN);
    /* Der getauschte Wizard ist spielbar. */
    acts(&s, "0 0 0 1");
    acts(&s, "b1 y3 r1");
    CHECK_LEGAL(&s, "W");
}

TEST(werewolf_swapped_card_playable, "R-09") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | b1 b2 | WW y3 | r1 r2", "r7");
    act(&s, "g");
    bid_zero(&s);
    acts(&s, "b1");
    CHECK_LEGAL(&s, "y3");
    CHECK_LEGAL(&s, "r7"); /* getauscht: Rot 7 hat der Werwolf-Besitzer jetzt auf der Hand */
    CHECK_ILLEGAL(&s, "WW");
}

TEST(werewolf_as_revealed_card_dealer_chooses, "R-07/R-08") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | b1 b2 | y3 y4 | r1 r2", "WW");
    CHECK_EQ_INT(s.phase, PHASE_TRUMP_CHOICE);
    CHECK_EQ_INT(s.werewolf_player, NO_PLAYER);
    CHECK_EQ_INT(s.current, 0);
    CHECK(round_validate(&s) == NULL);
}

int main(void) {
    RUN(juggler_pass_left);
    RUN(juggler_last_trick_no_pass);
    RUN(juggler_with_bomb_still_passes);
    RUN(juggler_pass_may_be_any_card_incl_specials);
    RUN(cloud_winner_changes_bid);
    RUN(cloud_player_wins_own_cloud);
    RUN(cloud_bid_zero_only_plus);
    RUN(cloud_with_bomb_no_change);
    RUN(cloud_bid_r_only_minus);
    RUN(cloud_in_last_trick_still_applies);
    RUN(a04_house_rule_after_cloud);
    RUN(juggler_and_cloud_order);
    RUN(werewolf_swap_and_choice);
    RUN(werewolf_choose_no_trump);
    RUN(werewolf_replaces_dealer_choice);
    RUN(werewolf_swapped_card_playable);
    RUN(werewolf_as_revealed_card_dealer_chooses);
    return test_report();
}
