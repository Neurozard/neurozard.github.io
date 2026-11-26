/* Bots (RULES.md B-01 … B-04): Legalität in allen Mischungen, Heuristik-Szenarien, Registry. */
#include <stdlib.h>

#include "bot_fuzz_core.h"
#include "bots/heuristic.h"
#include "helpers.h"
#include "notation/card_notation.h"

/* `make check`: 120 je Mischung, `make test`: 20 */
#define BOTFUZZ_GAMES_DEBUG ((int)test_n(120, 20))

TEST(all_bot_mixes_play_only_legal_actions, "B-01/I-07") {
    BotFuzzStats st;
    int failed = botfuzz_run(BOTFUZZ_GAMES_DEBUG, 2026, 1, stdout, &st, BOTFUZZ_NMIXES_FAST);
    CHECK_EQ_INT(failed, 0);
    CHECK_EQ_U64(st.games, (uint64_t)BOTFUZZ_GAMES_DEBUG * BOTFUZZ_NMIXES_FAST);
    CHECK(st.oracle_actions > 0);
    CHECK(st.heuristic_actions > 0);
    CHECK(st.random_actions > 0);
    printf("    %" PRIu64 " Partien, %" PRIu64 " Aktionen (Orakel %" PRIu64 ", Heuristik %" PRIu64 ", Zufall %" PRIu64 ")\n", st.games,
           st.actions, st.oracle_actions, st.heuristic_actions, st.random_actions);
}

TEST(registry_names_and_errors, "B-03") {
    SeatBot b;
    char err[200];
    CHECK(bot_create("zufall", BOT_FOR_SOLO, &b, err, sizeof err));
    CHECK_EQ_STR(b.bot.name, "zufall");
    CHECK(bot_create("HEURISTIK", BOT_FOR_TABLE, &b, err, sizeof err));
    CHECK_EQ_STR(b.bot.name, "heuristik");
    CHECK(b.bot.detail != NULL && b.bot.detail[0]);
    CHECK(b.bot.choose != NULL);
    CHECK(!bot_create("gibtesnicht", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK(strstr(err, "Unbekannter Bot") != NULL);
    CHECK(bot_create("such", BOT_FOR_SOLO, &b, err, sizeof err));       /* Such-Engine: überall erlaubt */
    CHECK_EQ_STR(b.bot.name, "such");
    CHECK_EQ_STR(bot_detail(&b.bot), "PIMC 400 Welten");
    CHECK(bot_create("Such:samples=50,ziel=relativ,gewicht=an", BOT_FOR_TABLE, &b, err, sizeof err));
    CHECK_EQ_INT(b.bot.sp.samples, 50);
    CHECK_EQ_INT(b.bot.sp.objective, SEARCH_RELATIVE);
    CHECK(b.bot.sp.weight_bids);
    CHECK_EQ_STR(bot_detail(&b.bot), "PIMC 50 Welten, relativ, Ansage-Gewichtung");
    CHECK(bot_create("such:zeit=500ms", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK_EQ_INT(b.bot.sp.samples, 0);
    CHECK(b.bot.sp.time_ms == 500);
    CHECK(!bot_create("such:samples=0", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK(!bot_create("such:ziel=blau", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK(!bot_create("such:unsinn=3", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK(strstr(err, "Unbekannter Parameter") != NULL);
    CHECK(!bot_create("heuristik:samples=5", BOT_FOR_ARENA, &b, err, sizeof err));   /* nur such hat Parameter */
    CHECK(strstr(err, "keine Parameter") != NULL);
    CHECK(!bot_create("netz", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK(!bot_create("", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK_EQ_STR(bot_display_name("heuristik"), "Heuristik");
    CHECK_EQ_STR(bot_display_name("such"), "Such");
    char lab[80];
    CHECK(bot_create("such:samples=200", BOT_FOR_ARENA, &b, err, sizeof err));
    bot_label(&b.bot, lab, sizeof lab);
    CHECK_EQ_STR(lab, "Such 200");
}

TEST(bot_list_splits_parameters_from_entries, "B-03") {
    const char *list = "such:samples=400,ziel=eigen,heuristik,zufall:2";
    const char *p = list;
    char item[100];
    CHECK(bot_list_next(&p, item, sizeof item));
    CHECK_EQ_STR(item, "such:samples=400,ziel=eigen");
    CHECK(bot_list_next(&p, item, sizeof item));
    CHECK_EQ_STR(item, "heuristik");
    CHECK(bot_list_next(&p, item, sizeof item));
    CHECK_EQ_STR(item, "zufall:2");
    CHECK_EQ_INT(*p, 0);
    p = "a,,b";
    CHECK(bot_list_next(&p, item, sizeof item));
    CHECK(!bot_list_next(&p, item, sizeof item));      /* leerer Eintrag */
    p = "heuristik,";
    CHECK(!bot_list_next(&p, item, sizeof item));      /* Komma am Ende */
    p = "such:samples=3";
    CHECK(bot_list_next(&p, item, sizeof item));
    CHECK_EQ_STR(item, "such:samples=3");
}

/* --- Szenarien für die Heuristik ---------------------------------------------- */

static void step(RoundState *s, InfoState *is, const char *tok) {
    Action a;
    if (notation_parse_action(s, tok, &a) != NOTE_OK || !round_is_legal(s, a)) {
        TEST_FAIL_AT("Aktion \"%s\" nicht lesbar/legal", tok);
        return;
    }
    RoundEvent ev;
    round_apply_ev(s, a, &ev);
    for (int p = 0; p < s->cfg.players; p++) {
        RoundEvent v;
        event_view_for(&ev, p, &v);
        CHECK(infostate_observe(&is[p], &v));
    }
}
static void steps(RoundState *s, InfoState *is, const char *seq) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", seq);
    for (char *p = strtok(buf, " "); p; p = strtok(NULL, " ")) step(s, is, p);
}
static void start(RoundState *s, InfoState *is, int players, int dealer, int round, const char *hands, const char *trump) {
    setup_round(s, cfg_std(), players, dealer, round, hands, trump);
    for (int p = 0; p < players; p++) CHECK(infostate_from_round(&is[p], s, p));
}
static Card C(const char *tok) {
    CardToken t;
    if (notation_parse_card(tok, &t) != NOTE_OK) TEST_FAIL_AT("Karte \"%s\" nicht lesbar", tok);
    return t.card;
}
static bool is_play(Action a, const char *tok) {
    Card c = C(tok);
    return a.type == ACT_PLAY && (a.card == c || (card_is_wizard(c) && card_is_wizard(a.card)) || (card_is_jester(c) && card_is_jester(a.card)));
}

TEST(heuristic_bids_follow_hand_strength, "B-04") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Runde 3, Geber p4: p1 sagt zuerst an. Wizard, Wizard, Drache sind (fast) sichere Stiche. */
    start(&s, is, 4, 3, 3, "W W D | b1 b2 b3 | r1 r2 r3 | g1 g2 g3", "y5");
    Action a = heuristic_choose(NULL, &is[0]);
    CHECK_EQ_INT(a.type, ACT_BID);
    CHECK_EQ_INT(a.arg, 3);
    /* Narr, Narr, Fee: keine Stiche. */
    start(&s, is, 4, 3, 3, "N N F | b1 b2 b3 | r1 r2 r3 | g1 g2 g3", "y5");
    a = heuristic_choose(NULL, &is[0]);
    CHECK_EQ_INT(a.type, ACT_BID);
    CHECK_EQ_INT(a.arg, 0);
    /* Bombe zählt nicht. */
    start(&s, is, 4, 3, 3, "B N N | b1 b2 b3 | r1 r2 r3 | g1 g2 g3", "y5");
    CHECK_EQ_INT(heuristic_choose(NULL, &is[0]).arg, 0);
    /* Hohe Trümpfe sind besser als niedrige Karten einer Nebenfarbe. */
    start(&s, is, 4, 3, 3, "y13 y12 y11 | b1 b2 b3 | r1 r2 r3 | g1 g2 g3", "y5");
    double hi_trump = heuristic_expected_tricks(NULL, &is[0]);
    start(&s, is, 4, 3, 3, "r2 r3 r4 | b1 b2 b3 | y1 y2 y3 | g1 g2 g3", "y5");
    double low_side = heuristic_expected_tricks(NULL, &is[0]);
    CHECK(hi_trump > 1.0);
    CHECK(low_side < 0.5);
    CHECK(hi_trump > low_side + 0.8);
    /* Hohe Karten zählen mit weniger Spielern mehr. */
    start(&s, is, 3, 2, 3, "r13 r12 r11 | b1 b2 b3 | g1 g2 g3", "y5");
    double three = heuristic_expected_tricks(NULL, &is[0]);
    start(&s, is, 6, 5, 3, "r13 r12 r11 | b1 b2 b3 | g1 g2 g3 | b4 b5 b6 | g4 g5 g6 | r1 r2 r3", "y5");
    double six = heuristic_expected_tricks(NULL, &is[0]);
    CHECK(three > six);
}

TEST(heuristic_bid_respects_house_rule, "B-04/R-11") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Runde 2, 3 Spieler, Geber p1 (zuletzt): p2 und p3 sagen 0. Mit Wizard und Drache wären 2 Stiche richtig, die Summe
     * darf aber nicht 2 sein → die nächstbeste erlaubte Ansage. */
    start(&s, is, 3, 0, 2, "W D | b1 b2 | g1 g2", "y5");
    steps(&s, is, "0 0");
    Action a = heuristic_choose(NULL, &is[0]);
    CHECK_EQ_INT(a.type, ACT_BID);
    CHECK_EQ_INT(a.arg, 1);
    CHECK(round_is_legal(&s, a));
}

/* Runde 3, 3 Spieler, Geber p3 (Index 2), Eröffner p1... Hilfsaufbau mit Ansagen und Zügen. */
TEST(heuristic_loses_with_the_highest_safe_card, "B-04") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* p1 (Index 0) sagt 0 an und spielt hinter p2, der Rot 12 eröffnet: alle Rot-Karten von p1 verlieren sicher; die
     * höchste wird abgeworfen (gefährliche Karten früh loswerden). Trumpf Grün: p3 könnte stechen, ändert nichts. */
    start(&s, is, 3, 0, 3, "r5 r9 r11 | r12 b1 b2 | g1 g2 g3", "g7");
    steps(&s, is, "1 1 0");   /* Ansagen: p2, p3, p1 (Geber, sagt 0) */
    CHECK_EQ_INT(s.current, 1);
    steps(&s, is, "r12");
    CHECK_EQ_INT(s.current, 2);
    steps(&s, is, "g1");      /* p3 sticht mit Grün */
    CHECK_EQ_INT(s.current, 0);
    Action a = heuristic_choose(NULL, &is[0]);
    CHECK(is_play(a, "r11"));
}

TEST(heuristic_wins_with_the_cheapest_sure_card, "B-04") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* p1 ist als Letzter dran, braucht einen Stich (Ansage 1) und kann mit Rot 7 oder Rot 12 gewinnen: Rot 7 genügt. */
    start(&s, is, 3, 0, 3, "r7 r12 b3 | r6 b1 b2 | r3 g1 g2", "y7");
    steps(&s, is, "1 0 1");   /* p2 = 1, p3 = 0, p1 (Geber) = 1 → Summe 2 ≠ 3 */
    steps(&s, is, "r6 r3");
    CHECK_EQ_INT(s.current, 0);
    Action a = heuristic_choose(NULL, &is[0]);
    CHECK(is_play(a, "r7"));
}

TEST(heuristic_uses_fool_and_bomb_to_avoid_unwanted_tricks, "B-04") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* p1 will keinen Stich mehr (Ansage 0), alle seine Rot-Karten würden aber gewinnen: Narr abwerfen. */
    start(&s, is, 3, 0, 3, "r12 N b3 | r2 b1 b2 | r5 g1 g2", "y7");
    steps(&s, is, "1 1 0");
    steps(&s, is, "r2 r5");
    Action a = heuristic_choose(NULL, &is[0]);
    CHECK(is_play(a, "N"));
    /* Ohne Narr: die Bombe zerstört den Stich, den sonst p1 gewinnen würde. */
    start(&s, is, 3, 0, 3, "r12 B b3 | r2 b1 b2 | r5 g1 g2", "y7");
    steps(&s, is, "1 1 0");
    steps(&s, is, "r2 r5");
    a = heuristic_choose(NULL, &is[0]);
    CHECK(is_play(a, "B"));
    /* Wer noch Stiche braucht, spielt die Bombe nicht. */
    start(&s, is, 3, 0, 3, "r12 B b3 | r2 b1 b2 | r5 g1 g2", "y7");
    steps(&s, is, "1 0 1");
    steps(&s, is, "r2 r5");
    a = heuristic_choose(NULL, &is[0]);
    CHECK(is_play(a, "r12"));
}

TEST(heuristic_picks_strongest_suit_as_trump, "B-04") {
    RoundState s;
    InfoState is[MAX_PLAYERS];
    /* Runde 5, Geber p1 deckt einen Wizard auf und wählt: Grün ist seine stärkste Farbe. */
    start(&s, is, 4, 0, 5, "g13 g12 g11 r2 b1 | b2 b3 b4 b5 b6 | r3 r4 r5 r6 r7 | y1 y2 y3 y4 y5", "W");
    CHECK_EQ_INT(s.phase, PHASE_TRUMP_CHOICE);
    Action a = heuristic_choose(NULL, &is[0]);
    CHECK_EQ_INT(a.type, ACT_TRUMP);
    CHECK_EQ_INT(a.arg, SUIT_GREEN);
}

int main(void) {
    RUN(all_bot_mixes_play_only_legal_actions);
    RUN(registry_names_and_errors);
    RUN(bot_list_splits_parameters_from_entries);
    RUN(heuristic_bids_follow_hand_strength);
    RUN(heuristic_bid_respects_house_rule);
    RUN(heuristic_loses_with_the_highest_safe_card);
    RUN(heuristic_wins_with_the_cheapest_sure_card);
    RUN(heuristic_uses_fool_and_bomb_to_avoid_unwanted_tricks);
    RUN(heuristic_picks_strongest_suit_as_trump);
    return test_report();
}
