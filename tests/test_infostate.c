/* Tests für den Informationszustand (RULES.md §15, I-01 … I-08). */
#include <stdlib.h>

#include "bots/random_policy.h"
#include "core/infostate.h"
#include "helpers.h"
#include "notation/card_notation.h"

static Card C(const char *tok) {
    CardToken t;
    if (notation_parse_card(tok, &t) != NOTE_OK) TEST_FAIL_AT("Karte \"%s\" nicht lesbar", tok);
    return t.card;
}

/* Spielt eine Aktion in Notation in der Wahrheit und füttert alle InfoStates (Sicht gefiltert). */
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
        char why[160];
        if (!infostate_check_event(&is[p], &v, why, sizeof why)) {
            TEST_FAIL_AT("Spieler %d lehnt \"%s\" ab: %s", p, tok, why);
            continue;
        }
        CHECK(infostate_observe(&is[p], &v));
        CHECK(infostate_consistent_with(&is[p], s));
    }
}
static void steps(RoundState *s, InfoState *is, const char *seq) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", seq);
    for (char *p = strtok(buf, " "); p; p = strtok(NULL, " ")) step(s, is, p);
}
static void start(RoundState *s, InfoState *is, int players, int dealer, int round, const char *hands,
                  const char *trump) {
    setup_round(s, cfg_std(), players, dealer, round, hands, trump);
    for (int p = 0; p < players; p++) CHECK(infostate_from_round(&is[p], s, p));
}

TEST(infostate_size_and_start, "I-01") {
    CHECK(sizeof(InfoState) < 1024);
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 0, 2, "y10 r3 | b5 N | g2 W | b1 b2", "g7");
    for (int p = 0; p < 4; p++) {
        CHECK(infostate_consistent_with(&is[p], &s));
        CHECK_EQ_INT(is[p].phase, PHASE_BIDDING);
    }
    /* Unbekannt: 67 − eigene Hand (2) − offene Karte (1) = 64 = Gegnerhände (6) + Stapel (58). */
    CHECK_EQ_INT(cs_count(is[0].unknown), 64);
    CHECK_EQ_INT(is[0].stack_size, 58);
    CHECK(!cs_contains(is[0].unknown, C("g7")));
    CHECK(!cs_contains(is[0].unknown, C("y10")));
    CHECK_EQ_INT(infostate_unknown_count(&is[0], 2), 2);
}

TEST(void_suit_inferred_from_number_card, "I-02") {
    RoundState s;
    InfoState is[4];
    /* P2 eröffnet r5 (Geber P1); P3 hat Rot, spielt aber b4 → hat sicher kein Rot (für alle sichtbar). */
    start(&s, is, 4, 0, 3, "g1 g2 g3 | r5 b4 b9 | y1 g5 y2 | r2 y3 y4", "b7");
    steps(&s, is, "0 1 0 0");  /* Ansagen P2, P3, P4, P1 (Summe 1 ≠ 3) */
    steps(&s, is, "r5 y1");    /* P3 (Index 2) hat kein Rot und spielt y1: keine Folgerung, er hat ja keins */
    CHECK_EQ_INT(is[0].void_suits[2], 0 | (1 << SUIT_RED));
    CHECK_EQ_INT(is[3].void_suits[2], 1 << SUIT_RED);
    CHECK_EQ_INT(is[0].void_suits[3], 0);
    CHECK(!infostate_possible(&is[0], 2, C("r9")));
    CHECK(infostate_possible(&is[0], 3, C("r9")));
}

TEST(free_cards_prove_nothing, "I-02/R-15") {
    RoundState s;
    InfoState is[4];
    /* P3 hat Rot, spielt aber den Narren: erlaubt, also keine Fehlfarbe. */
    start(&s, is, 4, 0, 3, "g1 g2 g3 | r5 b4 b9 | r2 g5 N | y2 y3 y4", "b7");
    steps(&s, is, "0 1 0 0 r5 N");
    CHECK_EQ_INT(is[0].void_suits[2], 0);
}

TEST(no_void_when_trick_free, "I-02/R-17") {
    RoundState s;
    InfoState is[4];
    /* Wizard eröffnet: Stich frei, niemand muss bedienen → P3 spielt b4 ohne Folgerung. */
    start(&s, is, 4, 0, 3, "g1 g2 g3 | W b4 b9 | r2 b6 y1 | y2 y3 y4", "b7");
    steps(&s, is, "0 1 0 0 W b6");
    CHECK_EQ_INT(is[0].void_suits[2], 0);
}

TEST(werewolf_card_known_for_opponent_and_own, "I-03/R-09") {
    RoundState s;
    InfoState is[4];
    /* P3 (Index 2) hält den Werwolf; P1 sieht: Trumpfkarte g7 liegt bei P3. */
    start(&s, is, 4, 0, 2, "y10 r3 | b5 N | WW W | b1 b2", "g7");
    CHECK_EQ_INT(s.werewolf_player, 2);
    CHECK_EQ_INT(is[0].phase, PHASE_WEREWOLF_CHOICE);
    CHECK_EQ_INT(is[0].current, 2);
    CHECK(cs_contains(is[0].known[2], C("g7")));
    CHECK(!cs_contains(is[0].unknown, C("g7")));
    CHECK(!cs_contains(is[0].unknown, C("WW")));
    CHECK_EQ_INT(infostate_unknown_count(&is[0], 2), 1);
    CHECK(cs_contains(is[2].hand, C("g7")));
    CHECK(!cs_contains(is[2].hand, C("WW")));
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(infostate_legal_own_actions(&is[2], legal), 5);
    CHECK_EQ_INT(infostate_legal_own_actions(&is[0], legal), 0);
    steps(&s, is, "b");
    CHECK_EQ_INT(is[0].trump, SUIT_BLUE);
    CHECK_EQ_INT(is[0].phase, PHASE_BIDDING);
}

TEST(announce_werewolf_of_opponent_later, "I-03/R-09") {
    InfoState is;
    RuleConfig cfg = rule_config_default(4);
    CHECK_EQ_INT(infostate_init(&is, &cfg, 2, 0, 0, cs_add(cs_single(C("y10")), C("r3")), C("g7")), SETUP_OK);
    CHECK_EQ_INT(is.phase, PHASE_BIDDING);
    CHECK_EQ_INT(is.trump, SUIT_GREEN);
    CHECK(infostate_announce_werewolf(&is, 3));
    CHECK_EQ_INT(is.phase, PHASE_WEREWOLF_CHOICE);
    CHECK_EQ_INT(is.current, 3);
    CHECK_EQ_INT(is.trump, SUIT_NONE);
    CHECK(cs_contains(is.known[3], C("g7")));
    CHECK(!infostate_announce_werewolf(&is, 2)); /* schon vergeben */
    /* Der Nutzer hält den Werwolf selbst: Ansage eines anderen ist unmöglich. */
    CHECK_EQ_INT(infostate_init(&is, &cfg, 2, 0, 0, cs_add(cs_single(C("WW")), C("r3")), C("g7")), SETUP_OK);
    CHECK_EQ_INT(is.phase, PHASE_WEREWOLF_CHOICE);
    CHECK(cs_contains(is.hand, C("g7")));
    CHECK(!infostate_announce_werewolf(&is, 1));
    /* Werwolf als offene Karte: niemand kann ihn halten. */
    CHECK_EQ_INT(infostate_init(&is, &cfg, 2, 0, 0, cs_add(cs_single(C("y10")), C("r3")), C("WW")), SETUP_OK);
    CHECK_EQ_INT(is.phase, PHASE_TRUMP_CHOICE);
    CHECK(!infostate_announce_werewolf(&is, 1));
    /* Nach der ersten Ansage ist es zu spät. */
    CHECK_EQ_INT(infostate_init(&is, &cfg, 2, 0, 0, cs_add(cs_single(C("y10")), C("r3")), C("g7")), SETUP_OK);
    RoundEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.phase = PHASE_BIDDING;
    ev.actor = 1;
    ev.action = act_bid(1);
    CHECK(infostate_observe(&is, &ev));
    CHECK(!infostate_announce_werewolf(&is, 3));
}

/* Jongleur-Stich in Runde 3 (Geber P1, Eröffner P2): P2 eröffnet JO:y, alle folgen, JO gewinnt.
 * Weitergabe in der Reihenfolge P2, P3, P4, P1. */
static void juggler_setup(RoundState *s, InfoState *is) {
    start(s, is, 4, 0, 3, "y5 g1 g2 | JO r5 b4 | r2 g5 y1 | y2 y3 N", "b7");
    steps(s, is, "0 0 1 1");
    steps(s, is, "JO:y y1 y3 y5");
}

TEST(juggler_pass_knowledge, "I-04/R-26/A-07") {
    RoundState s;
    InfoState is[4];
    juggler_setup(&s, is);
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK_EQ_INT(s.current, 1);
    CHECK_EQ_INT(is[0].phase, PHASE_JUGGLER_PASS);
    steps(&s, is, "b4 r2 y2");
    CHECK_EQ_INT(is[0].pass_count, 3);
    CHECK_EQ_INT(is[0].given, CARD_NONE);
    steps(&s, is, "g1"); /* P1 (Nutzer) gibt g1 an P2 */
    CHECK_EQ_INT(is[0].given, C("g1"));
    CHECK_EQ_INT(is[0].received, C("y2"));
    CHECK(cs_contains(is[0].known[1], C("g1")));   /* g1 liegt jetzt sicher beim linken Nachbarn */
    CHECK(cs_contains(is[0].hand, C("y2")));
    CHECK(!cs_contains(is[0].hand, C("g1")));
    CHECK(!cs_contains(is[0].unknown, C("y2")));
    CHECK(!cs_contains(is[0].unknown, C("g1")));
    /* Fremde Weitergaben bleiben unsichtbar: jeder kennt nur gegeben und erhalten. */
    CHECK_EQ_INT(is[1].given, C("b4"));
    CHECK_EQ_INT(is[1].received, C("g1"));
    CHECK_EQ_INT(is[2].given, C("r2"));
    CHECK_EQ_INT(is[2].received, C("b4"));
    CHECK_EQ_INT(is[3].given, C("y2"));
    CHECK_EQ_INT(is[3].received, C("r2"));
    CHECK(!cs_contains(is[0].known[2], C("r2")));  /* nichts über P3s Weitergabe gelernt */
    CHECK_EQ_INT(cs_count(is[0].known[2]), 0);
    CHECK_EQ_INT(is[0].phase, PHASE_PLAY);
    CHECK_EQ_INT(is[0].current, 1);
}

/* Runde 4, Geber P4, Eröffner P1 (Nutzer): P2 und P4 haben kein Gelb (Fehlfarben), P3 spielt den Jongleur. */
static void void_setup(RoundState *s, InfoState *is) {
    start(s, is, 4, 3, 4, "y5 y6 g1 g2 | b4 b9 r2 b5 | JO y1 g5 b6 | b7 b3 N g4", "g9");
    steps(s, is, "1 1 1 0");
    steps(s, is, "y5 b4 JO:r b7");
}

TEST(juggler_pass_void_reset_with_exception, "I-04/R-26") {
    RoundState s;
    InfoState is[4];
    void_setup(&s, is);
    CHECK((is[0].void_suits[1] >> SUIT_YELLOW) & 1);
    CHECK((is[0].void_suits[3] >> SUIT_YELLOW) & 1);
    CHECK_EQ_INT(is[0].void_suits[2], 0);
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK_EQ_INT(s.current, 0);
    steps(&s, is, "g1 b9 y1 b3");
    /* P2 (linker Nachbar) bekam g1 – grün, also bleibt „kein Gelb“ sicher; P4 (rechts) bekam Unbekanntes. */
    CHECK((is[0].void_suits[1] >> SUIT_YELLOW) & 1);
    CHECK_EQ_INT(is[0].void_suits[3], 0);
    CHECK_EQ_INT(is[0].void_suits[2], 0);
    CHECK(cs_contains(is[0].known[1], C("g1")));
}

TEST(juggler_pass_own_suit_ends_exception, "I-04/R-26") {
    RoundState s;
    InfoState is[4];
    void_setup(&s, is);
    steps(&s, is, "y6 b9 y1 b3"); /* der Nutzer gibt ein Gelb: P2 hat jetzt eventuell Gelb */
    CHECK_EQ_INT(is[0].void_suits[1], 0);
    CHECK(cs_contains(is[0].known[1], C("y6")));
}

/* X-12: Hatte auch der Weitergebende die Farbe nicht, bleibt die Fehlfarbe des Empfängers erhalten.
 * Runde 4, Geber P4, Eröffner P1: P2 und P3 haben kein Gelb, P4 gewinnt mit dem Jongleur. Weitergabe: P4, P1, P2, P3. */
TEST(juggler_pass_void_kept_when_giver_void_too, "X-12") {
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 3, 4, "y5 y6 g1 g2 | b4 b9 r2 b5 | b6 b3 r3 g5 | JO b7 N g4", "g9");
    steps(&s, is, "1 1 1 0");
    steps(&s, is, "y5 b4 b6 JO:y");
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK((is[0].void_suits[1] >> SUIT_YELLOW) & 1);
    CHECK((is[0].void_suits[2] >> SUIT_YELLOW) & 1);
    steps(&s, is, "b7 g1 b9 b3");
    /* P2 bekam g1 von mir (grün): bleibt ohne Gelb. P3 bekam etwas von P2, der auch kein Gelb hat: bleibt ohne Gelb.
     * P4 bekam etwas von P3 (kein Gelb), hatte aber vorher keine Fehlfarbe. */
    CHECK((is[0].void_suits[1] >> SUIT_YELLOW) & 1);
    CHECK((is[0].void_suits[2] >> SUIT_YELLOW) & 1);
    CHECK_EQ_INT(is[0].void_suits[3], 0);
    CHECK(infostate_consistent_with(&is[0], &s));
}

/* X-12: Hat der Weitergebende die Farbe vielleicht, wird die Fehlfarbe des Empfängers verworfen. */
TEST(juggler_pass_void_dropped_when_giver_may_have_suit, "X-12") {
    RoundState s;
    InfoState is[4];
    void_setup(&s, is);   /* P2 und P4 ohne Gelb, P3 unbekannt */
    steps(&s, is, "g1 b9 y1 b3");
    CHECK_EQ_INT(is[0].void_suits[3], 0);   /* P4 bekam eine Karte von P3, der Gelb haben kann */
}

/* Werwolf bei P4 (rechter Nachbar des Nutzers): die Trumpfkarte g9 liegt bei P4. */
static void werewolf_juggler_setup(RoundState *s, InfoState *is) {
    start(s, is, 4, 0, 3, "g1 g2 g3 | r5 b4 b9 | y1 g5 b6 | WW JO r2", "g9");
    steps(s, is, "b");
    steps(s, is, "1 1 0 0");
    steps(s, is, "r5 y1 JO:y g1");
}

TEST(juggler_pass_keeps_right_neighbours_known_cards, "I-04/R-09") {
    RoundState s;
    InfoState is[4];
    werewolf_juggler_setup(&s, is);
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK(cs_contains(is[0].known[3], C("g9")));
    steps(&s, is, "b4 g5 r2 g2"); /* P4 gibt r2 an den Nutzer; g9 bleibt bei P4 */
    CHECK_EQ_INT(is[0].received, C("r2"));
    CHECK(cs_contains(is[0].known[3], C("g9")));
    CHECK_EQ_INT(is[0].known[2], 0);
}

TEST(juggler_pass_known_card_may_be_received, "I-04/R-09") {
    RoundState s;
    InfoState is[4];
    werewolf_juggler_setup(&s, is);
    steps(&s, is, "b4 g5 g9 g2"); /* P4 gibt gerade die bekannte Karte weiter */
    CHECK_EQ_INT(is[0].received, C("g9"));
    CHECK(cs_contains(is[0].hand, C("g9")));
    CHECK_EQ_INT(is[0].known[3], 0);
}

TEST(event_view_hides_foreign_passes, "I-05/A-07") {
    RoundState s;
    InfoState is[4];
    juggler_setup(&s, is);
    Action a;
    CHECK_EQ_INT(notation_parse_action(&s, "b4", &a), NOTE_OK);
    RoundEvent ev, v;
    round_apply_ev(&s, a, &ev); /* P2 wählt b4 */
    event_view_for(&ev, 0, &v);
    CHECK_EQ_INT(v.card, CARD_UNKNOWN);
    CHECK_EQ_INT(v.action.card, CARD_UNKNOWN);
    CHECK_EQ_INT(v.actor, 1);
    event_view_for(&ev, 1, &v);
    CHECK_EQ_INT(v.card, C("b4"));
    const char *rest[] = {"r2", "y2", "g1"};
    for (int i = 0; i < 3; i++) {
        CHECK_EQ_INT(notation_parse_action(&s, rest[i], &a), NOTE_OK);
        round_apply_ev(&s, a, &ev);
    }
    CHECK(ev.pass_done);
    event_view_for(&ev, 0, &v);
    CHECK_EQ_INT(v.passed[0], C("g1"));
    CHECK_EQ_INT(v.passed[3], C("y2"));
    CHECK_EQ_INT(v.passed[1], CARD_UNKNOWN);
    CHECK_EQ_INT(v.passed[2], CARD_UNKNOWN);
    event_view_for(&ev, 2, &v);
    CHECK_EQ_INT(v.passed[1], C("b4"));
    CHECK_EQ_INT(v.passed[2], C("r2"));
    CHECK_EQ_INT(v.passed[0], CARD_UNKNOWN);
    CHECK_EQ_INT(v.passed[3], CARD_UNKNOWN);
}

static RoundEvent play_ev(int actor, const char *tok) {
    RoundEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.phase = PHASE_PLAY;
    ev.actor = (uint8_t)actor;
    CardToken t;
    notation_parse_card(tok, &t);
    ev.card = t.card;
    ev.action = act_play(t.card, t.mod == MOD_SUIT ? t.suit : t.mod == MOD_AS_JESTER ? GW_AS_JESTER : 0);
    return ev;
}

TEST(check_event_rejects_impossible, "I-06") {
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 0, 3, "g1 g2 g3 | r5 b4 b9 | r2 g5 y1 | y2 y3 y4", "b7");
    steps(&s, is, "0 1 0 0");
    char why[160];
    RoundEvent ev = play_ev(0, "g1");
    CHECK(!infostate_check_event(&is[0], &ev, why, sizeof why)); /* P2 ist an der Reihe */
    CHECK(strstr(why, "nicht an der Reihe") != NULL);
    ev = play_ev(1, "g2");
    CHECK(!infostate_check_event(&is[0], &ev, why, sizeof why));
    CHECK(strstr(why, "deiner Hand") != NULL);
    ev = play_ev(1, "b7");
    CHECK(!infostate_check_event(&is[0], &ev, why, sizeof why));
    CHECK(strstr(why, "Trumpfkarte") != NULL);
    ev = play_ev(1, "WW");
    CHECK(!infostate_check_event(&is[0], &ev, why, sizeof why));
    ev = play_ev(1, "r5");
    CHECK(infostate_check_event(&is[0], &ev, why, sizeof why));
    steps(&s, is, "r5");
    /* P3 hat Rot (r2), spielt aber g5: aus Sicht des Nutzers unplausibel, aber möglich → Folgerung „kein Rot“. */
    ev = play_ev(2, "g5");
    CHECK(infostate_check_event(&is[0], &ev, why, sizeof why));
    CHECK(infostate_observe(&is[0], &ev));
    CHECK((is[0].void_suits[2] >> SUIT_RED) & 1);
    CHECK(!infostate_possible(&is[0], 2, C("r9")));
    /* Danach darf P4 die schon gespielte r5 nicht nochmal legen; P3 keine rote Karte. */
    ev = play_ev(3, "r5");
    CHECK(!infostate_check_event(&is[0], &ev, why, sizeof why));
    CHECK(strstr(why, "gespielt") != NULL || strstr(why, "Stich") != NULL);
}

TEST(check_event_known_void_rejects_card, "I-06/I-02") {
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 0, 4, "g1 g2 g3 y5 | r5 r6 b4 b9 | r2 g6 y1 y2 | y3 y4 y7 N", "b7");
    steps(&s, is, "0 1 1 0"); /* P1: 0, P2: 1, P3: 1, P4: 0 – Summe 2 */
    steps(&s, is, "r5 r2 y3");  /* P4 hat kein Rot → sicher: kein Rot */
    CHECK((is[0].void_suits[3] >> SUIT_RED) & 1);
    steps(&s, is, "g1");
    /* P2 gewinnt mit r5? r2 < r5: P2 (r5) gewinnt; er eröffnet nächsten Stich. */
    char why[160];
    RoundEvent ev = play_ev(1, "r6");
    CHECK(infostate_check_event(&is[0], &ev, why, sizeof why));
    steps(&s, is, "r6 g6"); /* P3 spielt g6, hat aber r? (hat r2 gespielt, keine mehr) */
    ev = play_ev(3, "r9");
    CHECK(!infostate_check_event(&is[0], &ev, why, sizeof why));
    CHECK(strstr(why, "kein Rot") != NULL);
}

TEST(own_illegal_play_reason, "I-06/R-14") {
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 0, 3, "g1 g2 g3 | g5 b4 b9 | r2 g6 y1 | y2 y3 y4", "b7");
    steps(&s, is, "0 1 0 0 g5");
    /* P3 (Index 2) hat g6: muss Grün bedienen. */
    char why[160];
    RoundEvent ev = play_ev(2, "r2");
    CHECK(infostate_check_event(&is[0], &ev, why, sizeof why));   /* Nutzer weiß es nicht: nur unplausibel */
    CHECK(!infostate_check_event(&is[2], &ev, why, sizeof why));  /* P3 selbst: verboten */
    CHECK(strstr(why, "Grün bedienen") != NULL);
}

TEST(known_card_bedienpflicht_rejects, "I-06/R-14") {
    RoundState s;
    InfoState is[4];
    /* Werwolf bei P3 (Index 2): g7 liegt sicher dort. P2 spielt g3 aus; P3 darf nicht Rot legen. */
    start(&s, is, 4, 0, 2, "y10 r3 | g3 N | WW W | b1 b2", "g7");
    steps(&s, is, "r");        /* Werwolf-Trumpf rot */
    steps(&s, is, "0 1 0 0");
    char why[160];
    steps(&s, is, "g3");
    RoundEvent ev = play_ev(2, "b2");
    CHECK(infostate_check_event(&is[0], &ev, why, sizeof why) == false);
    CHECK(strstr(why, "kann p3 nicht halten") != NULL || strstr(why, "liegt sicher") != NULL ||
          strstr(why, "bedienen") != NULL);
}

TEST(observe_rejects_and_leaves_state, "I-06") {
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 0, 3, "g1 g2 g3 | r5 b4 b9 | r2 g5 y1 | y2 y3 y4", "b7");
    InfoState before = is[0];
    RoundEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.phase = PHASE_BIDDING;
    ev.actor = 0;                                 /* P2 (Index 1) ist an der Reihe */
    ev.action = act_bid(1);
    CHECK(!infostate_observe(&is[0], &ev));
    ev.actor = 1;
    ev.action = act_bid(9);                        /* größer als r */
    CHECK(!infostate_observe(&is[0], &ev));
    CHECK(memcmp(&before, &is[0], sizeof before) == 0);
}

TEST(house_rule_reason, "I-06/R-11") {
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 0, 3, "g1 g2 g3 | r5 b4 b9 | r2 g5 y1 | y2 y3 y4", "b7");
    steps(&s, is, "1 1 0");
    char why[160];
    RoundEvent ev;
    memset(&ev, 0, sizeof ev);
    ev.phase = PHASE_BIDDING;
    ev.actor = 0;
    ev.action = act_bid(1);
    CHECK(!infostate_check_event(&is[0], &ev, why, sizeof why)); /* Summe 1+1+0+1 = 3 = r */
    CHECK(strstr(why, "Hausregel") != NULL);
    Action legal[MAX_LEGAL_ACTIONS];
    CHECK_EQ_INT(infostate_legal_own_actions(&is[0], legal), 3);
}

TEST(from_round_rejects_midround, "I-01") {
    RoundState s;
    InfoState is;
    setup_play(&s, cfg_std(), 4, 0, 2, "y10 r3 | b5 N | g2 W | b1 b2", "g7");
    CHECK(!infostate_from_round(&is, &s, 0));
    setup_round(&s, cfg_std(), 4, 0, 2, "y10 r3 | b5 N | g2 W | b1 b2", "g7");
    CHECK(!infostate_from_round(&is, &s, 4));
    CHECK(infostate_from_round(&is, &s, 3));
}

TEST(infostate_print_smoke, "I-01") {
    RoundState s;
    InfoState is[4];
    start(&s, is, 4, 0, 3, "g1 g2 g3 | r5 b4 b9 | y2 g5 y1 | r2 y3 y4", "b7");
    steps(&s, is, "0 1 0 0 r5 y1");
    char buf[2048];
    size_t n = infostate_format(&is[0], buf, sizeof buf);
    CHECK(n > 50 && n < sizeof buf);
    CHECK(strstr(buf, "Fehlfarben") != NULL);
    CHECK(strstr(buf, "g1 g2 g3") != NULL);
    char tiny[8];
    CHECK(infostate_format(&is[0], tiny, sizeof tiny) == n); /* Länge unabhängig von der Puffergröße */
}

int main(void) {
    RUN(infostate_size_and_start);
    RUN(void_suit_inferred_from_number_card);
    RUN(free_cards_prove_nothing);
    RUN(no_void_when_trick_free);
    RUN(werewolf_card_known_for_opponent_and_own);
    RUN(announce_werewolf_of_opponent_later);
    RUN(juggler_pass_knowledge);
    RUN(juggler_pass_void_reset_with_exception);
    RUN(juggler_pass_own_suit_ends_exception);
    RUN(juggler_pass_void_kept_when_giver_void_too);
    RUN(juggler_pass_void_dropped_when_giver_may_have_suit);
    RUN(juggler_pass_keeps_right_neighbours_known_cards);
    RUN(juggler_pass_known_card_may_be_received);
    RUN(event_view_hides_foreign_passes);
    RUN(check_event_rejects_impossible);
    RUN(check_event_known_void_rejects_card);
    RUN(own_illegal_play_reason);
    RUN(known_card_bedienpflicht_rejects);
    RUN(observe_rejects_and_leaves_state);
    RUN(house_rule_reason);
    RUN(from_round_rejects_midround);
    RUN(infostate_print_smoke);
    return test_report();
}
