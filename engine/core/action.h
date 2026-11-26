/* Aktionen und ihre feste Ganzzahl-Kodierung (RULES.md R-31, Abschnitt 14).
 *
 * Alle acht Entscheidungsarten aus R-31 werden auf fünf Aktionstypen abgebildet:
 *   ACT_PLAY   Karte ausspielen (2) inkl. Farbe bei Jongleur/Wolke (4) und Seite des Gestaltwandlers (5)
 *   ACT_TRUMP  Trumpffarbe oder „kein Trumpf“ wählen (3 Geber, 6 Werwolf-Besitzer)
 *   ACT_PASS   Karte weitergeben (7)
 *   ACT_CLOUD  Wolke ±1 (8)
 *   ACT_BID    Ansage (1)
 *
 * Der Index (0 … NUM_ACTIONS-1) ist der Aktionsraum der späteren Netze. Er ändert sich nicht mehr. */
#ifndef WIZARD_CORE_ACTION_H
#define WIZARD_CORE_ACTION_H

#include <stdbool.h>
#include <stdint.h>

#include "core/card.h"

typedef enum {
    ACT_NONE = 0, /* ungültig / nicht gesetzt */
    ACT_PLAY,
    ACT_TRUMP,
    ACT_PASS,
    ACT_CLOUD,
    ACT_BID,
} ActionType;

/* Bedeutung von `arg`:
 *   ACT_PLAY   Jongleur/Wolke: Farbe 0–3; Gestaltwandler: GW_AS_WIZARD / GW_AS_JESTER; sonst 0
 *   ACT_TRUMP  Farbe 0–3 oder TRUMP_ARG_NONE
 *   ACT_CLOUD  +1 oder −1
 *   ACT_BID    Ansage 0–20
 *   ACT_PASS   nicht benutzt (0)
 * `card` ist bei ACT_PLAY und ACT_PASS gesetzt, sonst CARD_NONE (0xFF). */
typedef struct {
    uint8_t type;
    uint8_t card;
    int8_t arg;
} Action;

enum {
    GW_AS_WIZARD = 0,
    GW_AS_JESTER = 1,
    TRUMP_ARG_NONE = 4, /* „kein Trumpf“ */
};

/* Index-Layout (Summe 169). */
enum {
    ACT_PLAY_BASE = 0,    /* 0–63 Karte (ID), 64–67 Jongleur×Farbe, 68–71 Wolke×Farbe, 72–73 Gestaltwandler×Seite */
    ACT_PLAY_COUNT = 74,
    ACT_TRUMP_BASE = 74,  /* 74–77 Farbe, 78 kein Trumpf */
    ACT_TRUMP_COUNT = 5,
    ACT_PASS_BASE = 79,   /* 79–145 Karten-ID */
    ACT_PASS_COUNT = 67,
    ACT_CLOUD_BASE = 146, /* 146 = +1, 147 = −1 */
    ACT_CLOUD_COUNT = 2,
    ACT_BID_BASE = 148,   /* 148–168 = Ansage 0–20 */
    ACT_BID_COUNT = 21,
    NUM_ACTIONS = 169,
};

static inline Action act_play(Card c, int arg) {
    return (Action){ACT_PLAY, c, (int8_t)arg};
}
static inline Action act_trump(int suit_or_none) {
    return (Action){ACT_TRUMP, CARD_NONE, (int8_t)suit_or_none};
}
static inline Action act_pass(Card c) { return (Action){ACT_PASS, c, 0}; }
static inline Action act_cloud(int delta) { return (Action){ACT_CLOUD, CARD_NONE, (int8_t)delta}; }
static inline Action act_bid(int bid) { return (Action){ACT_BID, CARD_NONE, (int8_t)bid}; }

static inline bool action_equal(Action a, Action b) {
    return a.type == b.type && a.card == b.card && a.arg == b.arg;
}

/* Index einer Aktion, −1 bei ungültiger Aktion. Jede ID wird einzeln kodiert (auch die vier
 * Wizards/Narren); die Legalitätsliste des Regelkerns benutzt aber nur 52 bzw. 56 als Vertreter. */
static inline int action_to_index(Action a) {
    switch (a.type) {
    case ACT_PLAY:
        if (a.card < CARD_JUGGLER) return ACT_PLAY_BASE + a.card;
        if (a.card == CARD_JUGGLER || a.card == CARD_CLOUD) {
            if (a.arg < 0 || a.arg >= NUM_SUITS) return -1;
            return ACT_PLAY_BASE + 64 + (a.card - CARD_JUGGLER) * NUM_SUITS + a.arg;
        }
        if (a.card == CARD_SHAPESHIFTER) {
            if (a.arg != GW_AS_WIZARD && a.arg != GW_AS_JESTER) return -1;
            return ACT_PLAY_BASE + 72 + a.arg;
        }
        return -1;
    case ACT_TRUMP:
        if (a.arg < 0 || a.arg > TRUMP_ARG_NONE) return -1;
        return ACT_TRUMP_BASE + a.arg;
    case ACT_PASS:
        if (a.card >= NUM_CARDS) return -1;
        return ACT_PASS_BASE + a.card;
    case ACT_CLOUD:
        if (a.arg == 1) return ACT_CLOUD_BASE;
        if (a.arg == -1) return ACT_CLOUD_BASE + 1;
        return -1;
    case ACT_BID:
        if (a.arg < 0 || a.arg >= ACT_BID_COUNT) return -1;
        return ACT_BID_BASE + a.arg;
    default:
        return -1;
    }
}

/* Umkehrung; bei Index außerhalb 0 … NUM_ACTIONS-1 kommt ein ACT_NONE zurück. */
static inline Action action_from_index(int idx) {
    Action none = {ACT_NONE, CARD_NONE, 0};
    if (idx < 0 || idx >= NUM_ACTIONS) return none;
    if (idx < 64) return act_play((Card)idx, 0);
    if (idx < 72) return act_play((Card)(CARD_JUGGLER + (idx - 64) / NUM_SUITS), (idx - 64) % NUM_SUITS);
    if (idx < ACT_PLAY_COUNT) return act_play(CARD_SHAPESHIFTER, idx - 72);
    if (idx < ACT_PASS_BASE) return act_trump(idx - ACT_TRUMP_BASE);
    if (idx < ACT_CLOUD_BASE) return act_pass((Card)(idx - ACT_PASS_BASE));
    if (idx < ACT_BID_BASE) return act_cloud(idx == ACT_CLOUD_BASE ? 1 : -1);
    return act_bid(idx - ACT_BID_BASE);
}

/* Vertreter der Äquivalenzklasse: jeder Wizard → 52, jeder Narr → 56; `arg` bei Karten ohne
 * Variante auf 0. Der Regelkern behandelt gleichwertige Exemplare gleich. */
static inline Action action_canonical(Action a) {
    if (a.type == ACT_PLAY || a.type == ACT_PASS) {
        if (card_is_wizard(a.card)) a.card = CARD_WIZARD_FIRST;
        else if (card_is_jester(a.card)) a.card = CARD_JESTER_FIRST;
    }
    if (a.type == ACT_PASS) a.arg = 0;
    if (a.type == ACT_PLAY && a.card != CARD_JUGGLER && a.card != CARD_CLOUD &&
        a.card != CARD_SHAPESHIFTER)
        a.arg = 0;
    return a;
}

#endif
