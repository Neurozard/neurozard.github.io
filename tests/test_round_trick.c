/* Stichgewinn (R-19 … R-25). Alle Szenarien: Runde 1 (ein Stich), Geber 0, alle Ansagen 0.
 * Spielreihenfolge: P1, P2, …, P0. */
#include "helpers.h"

/* Spielt den einen Stich und prüft Gewinner (bzw. bei Bombe: nächster Eröffner). */
static void trick(int players, const char *hands, const char *trump, const char *plays, int winner,
                  bool bomb) {
    RoundState s;
    setup_play(&s, cfg_std(), players, 0, 1, hands, trump);
    acts(&s, plays);
    if (s.phase == PHASE_CLOUD_ADJUST) act(&s, "+1"); /* Wolke im Stich: Gewinner ändert die Ansage (R-27) */
    if (s.leader != winner || s.tricks_played != 1 || s.bomb_tricks != (bomb ? 1 : 0) ||
        (!bomb && s.tricks_won[winner] != 1) || !round_is_over(&s)) {
        TEST_FAIL_AT("Stich \"%s\" mit Händen \"%s\": Gewinner %d (erwartet %d), Bombe %d, Phase %s", plays,
                     hands, s.leader, winner, s.bomb_tricks, phase_name(s.phase));
    } else {
        test_checks_total++;
    }
}

TEST(value_juggler_between_7_and_8, "R-22/R-23") {
    trick(3, "y7 | y8 | JO", "g1", "y8 JO:y y7", 1, false);
    trick(3, "y3 | y7 | JO", "g1", "y7 JO:y y3", 2, false);
    trick(3, "y3 | JO | y9", "g1", "JO:y y9 y3", 2, false);
}

TEST(value_cloud_between_9_and_10, "R-22/R-23") {
    trick(3, "y3 | y9 | WO", "g1", "y9 WO:y y3", 2, false);
    trick(3, "y3 | y10 | WO", "g1", "y10 WO:y y3", 1, false);
}

TEST(value_juggler_cloud_in_trump_suit, "R-22") {
    /* Trumpf Grün: Jongleur/Wolke zählen in ihrer angesagten Farbe auch als Trumpf. */
    trick(3, "g7 | y13 | JO", "g1", "y13 JO:g g7", 2, false);
    trick(3, "g8 | y13 | JO", "g1", "y13 JO:g g8", 0, false);
    trick(3, "g9 | y13 | WO", "g1", "y13 WO:g g9", 2, false);
    trick(3, "g10 | y13 | WO", "g1", "y13 WO:g g10", 0, false);
}

TEST(value_called_suit_is_trick_suit, "R-13") {
    /* Jongleur/Wolke als erste Farbkarte bestimmen mit der angesagten Farbe die Stichfarbe. */
    trick(3, "y3 | JO | r9", "g1", "JO:y r9 y3", 1, false);  /* P2 hat nur Rot (kein Gelb) → frei, Rot ist Fehlfarbe */
    trick(3, "y3 | WO | y9", "g1", "WO:y y9 y3", 1, false);  /* Wolke 9¾ schlägt Gelb 9 */
}

TEST(win_trump_beats_suit, "R-22") {
    trick(3, "y9 | y13 | g2", "g1", "y13 g2 y9", 2, false);
}

TEST(win_highest_trump, "R-22") {
    trick(3, "g5 | g2 | g9", "g1", "g2 g9 g5", 2, false);
}

TEST(win_off_suit_never_wins, "R-23") {
    trick(4, "y6 | y5 | r13 | b13", "g1", "y5 r13 b13 y6", 0, false);
}

TEST(win_highest_of_led_suit, "R-23") {
    trick(4, "y2 | y5 | y12 | y9", "g1", "y5 y12 y9 y2", 2, false);
    trick(4, "y1 | y13 | y12 | y9", "g1", "y13 y12 y9 y1", 1, false);
}

TEST(win_first_wizard, "R-21") {
    trick(4, "W | W | y13 | W", "g1", "W y13 W W", 1, false);
    trick(4, "g2 | y5 | W | y9", "g1", "y5 W y9 g2", 2, false); /* Zauberer schlägt Trumpf */
}

TEST(win_shapeshifter_as_wizard, "R-21/R-18") {
    trick(4, "g7 | y5 | W | GW", "g1", "y5 W GW:W g7", 2, false);   /* Zauberer davor gewinnt */
    trick(4, "g8 | y5 | GW | y13", "g1", "y5 GW:W y13 g8", 2, false);
    trick(4, "g8 | GW | y13 | y5", "g1", "GW:W y13 y5 g8", 1, false);
}

TEST(win_dragon_beats_wizard, "R-20") {
    trick(4, "W | W | D | y13", "g1", "W D y13 W", 2, false);
    trick(4, "y2 | g13 | D | y3", "g1", "g13 D y3 y2", 2, false);
}

TEST(win_fairy_beats_dragon, "R-19") {
    trick(4, "y2 | D | F | W", "g1", "D F W y2", 2, false);
}

TEST(win_fairy_dragon_wizard_together, "R-19/R-20/R-21") {
    trick(4, "y2 | W | F | D", "g1", "W F D y2", 2, false);
}

TEST(win_fairy_without_dragon_is_jester, "R-24") {
    trick(4, "y2 | y5 | F | y3", "g1", "y5 F y3 y2", 1, false);   /* Fee ist kein Gewinner */
    trick(4, "y2 | F | y3 | y9", "g1", "F y3 y9 y2", 3, false);   /* Fee eröffnet wie ein Narr */
    trick(4, "y2 | F | W | y9", "g1", "F W y9 y2", 2, false);     /* Zauberer schlägt Fee */
}

TEST(win_only_jester_like_first_wins, "R-24") {
    trick(4, "N | N | F | GW", "g1", "N F GW:N N", 1, false);
    trick(4, "N | GW | N | F", "g1", "GW:N N F N", 1, false);
    trick(4, "N | F | N | GW", "g1", "F N GW:N N", 1, false);
}

TEST(bomb_removes_trick, "R-25") {
    /* Wer ohne die Bombe gewonnen hätte, eröffnet; der Stich zählt für niemanden. */
    trick(4, "y2 | y5 | B | y13", "g1", "y5 B y13 y2", 3, true);
}

TEST(bomb_with_dragon_fairy_wizard, "R-25/R-19/R-20/R-21") {
    trick(4, "y1 | W | B | D", "g1", "W B D y1", 3, true);   /* Drache */
    trick(4, "y1 | D | B | F", "g1", "D B F y1", 3, true);   /* Fee */
    trick(4, "W | y5 | B | W", "g1", "y5 B W W", 3, true);   /* erster Zauberer */
}

TEST(bomb_lead_and_winner_without_bomb, "R-25/A-05") {
    trick(4, "y1 | B | y3 | y9", "g1", "B y3 y9 y1", 3, true);   /* erste Farbkarte: Gelb */
    trick(4, "g2 | B | y3 | y9", "g1", "B y3 y9 g2", 0, true);   /* Trumpf schlägt */
}

TEST(bomb_with_only_jesters, "R-25/R-24") {
    trick(4, "N | N | B | F", "g1", "N B F N", 1, true);
}

TEST(bomb_round_with_fewer_tricks_than_round_number, "R-25/R-28/R-29") {
    RoundState s;
    setup_play(&s, cfg_std(), 3, 0, 2, "y3 g2 | B y1 | y4 r2", "g9");
    acts(&s, "B y4 y3");
    CHECK_EQ_INT(s.bomb_tricks, 1);
    CHECK_EQ_INT(s.leader, 2);
    CHECK_EQ_INT(s.tricks_won[0] + s.tricks_won[1] + s.tricks_won[2], 0);
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
    acts(&s, "r2 g2 y1");
    CHECK(round_is_over(&s));
    CHECK_EQ_INT(s.tricks_played, 2);
    CHECK_EQ_INT(s.tricks_won[0], 1); /* Trumpf Grün 2 gewinnt */
    CHECK_EQ_INT(s.bomb_tricks, 1);
    int sc[MAX_PLAYERS];
    round_scores(&s, sc);
    CHECK_EQ_INT(sc[0], -10); /* Ansage 0, 1 Stich */
    CHECK_EQ_INT(sc[1], 20);
    CHECK_EQ_INT(sc[2], 20);
    CHECK(round_validate(&s) == NULL);
}

int main(void) {
    RUN(value_juggler_between_7_and_8);
    RUN(value_cloud_between_9_and_10);
    RUN(value_juggler_cloud_in_trump_suit);
    RUN(value_called_suit_is_trick_suit);
    RUN(win_trump_beats_suit);
    RUN(win_highest_trump);
    RUN(win_off_suit_never_wins);
    RUN(win_highest_of_led_suit);
    RUN(win_first_wizard);
    RUN(win_shapeshifter_as_wizard);
    RUN(win_dragon_beats_wizard);
    RUN(win_fairy_beats_dragon);
    RUN(win_fairy_dragon_wizard_together);
    RUN(win_fairy_without_dragon_is_jester);
    RUN(win_only_jester_like_first_wins);
    RUN(bomb_removes_trick);
    RUN(bomb_with_dragon_fairy_wizard);
    RUN(bomb_lead_and_winner_without_bomb);
    RUN(bomb_with_only_jesters);
    RUN(bomb_round_with_fewer_tricks_than_round_number);
    return test_report();
}
