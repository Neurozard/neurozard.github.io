/* Test-Helfer für Szenario-Tests des Regelkerns: Runden aus Kurznotation aufsetzen,
 * Aktionen in Notation abspielen, Zustand prüfen. Setzt "test.h" voraus. */
#ifndef WIZARD_TESTS_HELPERS_H
#define WIZARD_TESTS_HELPERS_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "core/round.h"
#include "notation/round_notation.h"
#include "test.h"

/* Setzt eine Runde aus Notation auf, z. B.
 *   setup_round(&s, cfg, 4, 0, 3, "y10 r3 W | b5 N g2 | … | …", "g7");
 * `cfg` wird mit der Spieleranzahl überschrieben. Bei Fehler werden die Prüfungen als gescheitert gezählt. */
static inline void setup_round(RoundState *s, RuleConfig cfg, int players, int dealer, int round,
                               const char *hands, const char *trump) {
    cfg.players = (uint8_t)players;
    SetupStatus st = round_setup_notation(s, &cfg, round, dealer, hands, trump);
    if (st != SETUP_OK) {
        TEST_FAIL_AT("setup_round(\"%s\", trump \"%s\"): %s", hands, trump ? trump : "(null)",
                     setup_strerror(st));
        memset(s, 0, sizeof *s);
    }
}

static inline RuleConfig cfg_std(void) { return rule_config_default(4); }

/* Wie act(), aber ohne Prüfung und ohne Ausführung: Ist die Aktion in Notation jetzt legal? */
static inline bool is_legal_tok(const RoundState *s, const char *tok) {
    Action a;
    if (notation_parse_action(s, tok, &a) != NOTE_OK) return false;
    return round_is_legal(s, a);
}

/* Führt eine Aktion in Notation aus; sie muss lesbar und legal sein. */
static inline void act(RoundState *s, const char *tok) {
    Action a;
    NotationError e = notation_parse_action(s, tok, &a);
    if (e != NOTE_OK) {
        TEST_FAIL_AT("Aktion \"%s\" nicht lesbar (Phase %s)", tok, phase_name(s->phase));
        return;
    }
    if (!round_is_legal(s, a)) {
        TEST_FAIL_AT("Aktion \"%s\" nicht legal (Phase %s, Spieler %d)", tok, phase_name(s->phase),
                     s->current);
        round_print(s, stdout);
        return;
    }
    round_apply(s, a);
    const char *err = round_validate(s);
    if (err) {
        TEST_FAIL_AT("Invariante nach \"%s\" verletzt: %s", tok, err);
        round_print(s, stdout);
    }
}

/* Mehrere durch Leerzeichen getrennte Aktionen nacheinander. */
static inline void acts(RoundState *s, const char *seq) {
    char buf[256];
    snprintf(buf, sizeof buf, "%s", seq);
    for (char *p = strtok(buf, " "); p; p = strtok(NULL, " ")) act(s, p);
}

/* Spielt alle Ansagen mit 0 ab. */
static inline void bid_zero(RoundState *s) {
    while (s->phase == PHASE_BIDDING) act(s, "0");
}

/* Aufsetzen und alle Ansagen 0; Trumpfwahl muss durch die Trumpfkarte bereits feststehen. */
static inline void setup_play(RoundState *s, RuleConfig cfg, int players, int dealer, int round,
                              const char *hands, const char *trump) {
    setup_round(s, cfg, players, dealer, round, hands, trump);
    CHECK_EQ_INT(s->phase, PHASE_BIDDING);
    bid_zero(s);
}

/* Ist die Aktion in Notation legal? */
#define CHECK_LEGAL(s, tok) CHECK(is_legal_tok((s), (tok)))
#define CHECK_ILLEGAL(s, tok) CHECK(!is_legal_tok((s), (tok)))

/* Hand von Spieler p besteht genau aus den Karten in Notation (ohne W/N-Duplikate). */
static inline bool hand_is(const RoundState *s, int p, const char *cards) {
    CardSet want = CARDSET_EMPTY;
    char buf[256];
    snprintf(buf, sizeof buf, "%s", cards);
    for (char *t = strtok(buf, " "); t; t = strtok(NULL, " ")) {
        CardToken tok;
        if (notation_parse_card(t, &tok) != NOTE_OK) return false;
        want |= cs_single(tok.card);
    }
    return s->hands[p] == want;
}
#define CHECK_HAND(s, p, cards)                                                     \
    do {                                                                            \
        test_checks_total++;                                                        \
        if (!hand_is((s), (p), (cards))) {                                          \
            TEST_FAIL_AT("Hand von Spieler %d != \"%s\"", (p), (cards));            \
            round_print((s), stdout);                                               \
        }                                                                           \
    } while (0)

#endif
