/* Karten und Kartenmengen (RULES.md R-01, R-02). */
#ifndef WIZARD_CORE_CARD_H
#define WIZARD_CORE_CARD_H

#include <stdbool.h>
#include <stdint.h>

/* --- Karten-IDs (R-02) ------------------------------------------------------ */

typedef uint8_t Card;

enum {
    NUM_SUITS = 4,
    NUM_VALUES = 13,
    NUM_NUMBER_CARDS = NUM_SUITS * NUM_VALUES, /* 52 */
    NUM_WIZARDS = 4,
    NUM_JESTERS = 4,
    NUM_CARDS = 67,
};

typedef enum {
    SUIT_BLUE = 0,
    SUIT_RED = 1,
    SUIT_GREEN = 2,
    SUIT_YELLOW = 3,
    SUIT_NONE = -1,
} Suit;

enum {
    CARD_WIZARD_FIRST = 52, /* 52–55 */
    CARD_JESTER_FIRST = 56, /* 56–59 */
    CARD_DRAGON = 60,
    CARD_FAIRY = 61,
    CARD_BOMB = 62,
    CARD_WEREWOLF = 63,
    CARD_JUGGLER = 64,
    CARD_CLOUD = 65,
    CARD_SHAPESHIFTER = 66,
    CARD_NONE = 0xFF, /* „keine Karte“, z. B. bei Fehlern */
    CARD_UNKNOWN = 0xFE, /* Karte existiert, ist dem Betrachter aber verdeckt (Ereignisse in Spielersicht) */
};

/* Art einer Karte; Exemplare von Wizard/Narr sind gleichwertig. */
typedef enum {
    KIND_NUMBER,
    KIND_WIZARD,
    KIND_JESTER,
    KIND_DRAGON,
    KIND_FAIRY,
    KIND_BOMB,
    KIND_WEREWOLF,
    KIND_JUGGLER,
    KIND_CLOUD,
    KIND_SHAPESHIFTER,
    KIND_INVALID,
} CardKind;

static inline bool card_is_valid(Card c) { return c < NUM_CARDS; }
static inline bool card_is_number(Card c) { return c < NUM_NUMBER_CARDS; }
static inline bool card_is_wizard(Card c) {
    return c >= CARD_WIZARD_FIRST && c < CARD_WIZARD_FIRST + NUM_WIZARDS;
}
static inline bool card_is_jester(Card c) {
    return c >= CARD_JESTER_FIRST && c < CARD_JESTER_FIRST + NUM_JESTERS;
}
/* Sonderkarte = Drache … Gestaltwandler (60–66); Wizard/Narr sind keine. */
static inline bool card_is_special(Card c) { return c >= CARD_DRAGON && c < NUM_CARDS; }

/* Zahlenkarte aus Farbe (0–3) und Wert (1–13); CARD_NONE bei ungültiger Eingabe. */
static inline Card card_make(int suit, int value) {
    if (suit < 0 || suit >= NUM_SUITS || value < 1 || value > NUM_VALUES) return CARD_NONE;
    return (Card)(suit * NUM_VALUES + (value - 1));
}
/* Farbe einer Zahlenkarte, sonst SUIT_NONE. */
static inline Suit card_suit(Card c) {
    return card_is_number(c) ? (Suit)(c / NUM_VALUES) : SUIT_NONE;
}
/* Wert 1–13 einer Zahlenkarte, sonst 0. */
static inline int card_value(Card c) { return card_is_number(c) ? c % NUM_VALUES + 1 : 0; }

CardKind card_kind(Card c);
/* Deutscher Name für Ausgaben, z. B. „Blau 7“, „Zauberer“, „Drache“; „?“ bei ungültiger ID. */
const char *card_name(Card c);
/* Deutscher Farbname („Blau“, „Rot“, „Grün“, „Gelb“); „?“ bei ungültiger Farbe. */
const char *suit_name(int suit);

/* --- Kartenmengen ------------------------------------------------------------ */

typedef unsigned __int128 CardSet;

#define CARDSET_EMPTY ((CardSet)0)
#define CARDSET_ALL ((((CardSet)1) << NUM_CARDS) - 1)

static inline CardSet cs_single(Card c) {
    return card_is_valid(c) ? ((CardSet)1) << c : CARDSET_EMPTY;
}
static inline CardSet cs_add(CardSet s, Card c) { return s | cs_single(c); }
static inline CardSet cs_remove(CardSet s, Card c) { return s & ~cs_single(c); }
static inline bool cs_contains(CardSet s, Card c) { return (s & cs_single(c)) != 0; }
static inline bool cs_is_empty(CardSet s) { return s == 0; }
static inline int cs_count(CardSet s) {
    return __builtin_popcountll((uint64_t)s) + __builtin_popcountll((uint64_t)(s >> 64));
}
/* Kleinste Karte der Menge, CARD_NONE bei leerer Menge. */
static inline Card cs_first(CardSet s) {
    uint64_t lo = (uint64_t)s, hi = (uint64_t)(s >> 64);
    if (lo) return (Card)__builtin_ctzll(lo);
    if (hi) return (Card)(64 + __builtin_ctzll(hi));
    return CARD_NONE;
}
/* Entfernt die kleinste Karte aus *s und gibt sie zurück (CARD_NONE, wenn leer). */
static inline Card cs_pop_first(CardSet *s) {
    Card c = cs_first(*s);
    *s &= *s - 1; /* bei *s == 0 bleibt 0 & ~0 = 0 */
    return c;
}

/* Iteration in aufsteigender ID-Reihenfolge:
 *   Card c; CS_FOREACH(c, hand) { ... }
 * Die Menge wird kopiert; Änderungen an `hand` im Rumpf wirken nicht auf die Schleife. */
#define CS_FOREACH(card, set)                                                   \
    for (CardSet cs_it_##card = (set);                                          \
         !cs_is_empty(cs_it_##card) && (((card) = cs_pop_first(&cs_it_##card)), 1);)

/* Zahlenkarten einer Farbe (0–3) als Menge. */
CardSet cs_suit_mask(int suit);

#endif
