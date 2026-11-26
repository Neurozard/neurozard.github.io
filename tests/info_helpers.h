/* Szenario-Helfer mit InfoStates (Bots, Suche): Runde aufsetzen und Züge für alle Spieler beobachten. */
#ifndef WIZARD_TESTS_INFO_HELPERS_H
#define WIZARD_TESTS_INFO_HELPERS_H

#include "helpers.h"
#include "core/infostate.h"
#include "notation/card_notation.h"

static inline void step(RoundState *s, InfoState *is, const char *tok) {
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
static inline void steps(RoundState *s, InfoState *is, const char *seq) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", seq);
    for (char *p = strtok(buf, " "); p; p = strtok(NULL, " ")) step(s, is, p);
}
static inline void start(RoundState *s, InfoState *is, int players, int dealer, int round, const char *hands, const char *trump) {
    setup_round(s, cfg_std(), players, dealer, round, hands, trump);
    for (int p = 0; p < players; p++) CHECK(infostate_from_round(&is[p], s, p));
}
static inline Card C(const char *tok) {
    CardToken t;
    if (notation_parse_card(tok, &t) != NOTE_OK) TEST_FAIL_AT("Karte \"%s\" nicht lesbar", tok);
    return t.card;
}
static inline bool is_play(Action a, const char *tok) {
    Card c = C(tok);
    return a.type == ACT_PLAY && (a.card == c || (card_is_wizard(c) && card_is_wizard(a.card)) || (card_is_jester(c) && card_is_jester(a.card)));
}

#endif
