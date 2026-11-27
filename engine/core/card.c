#include "core/card.h"

CardKind card_kind(Card c) {
    if (card_is_number(c)) return KIND_NUMBER;
    if (card_is_wizard(c)) return KIND_WIZARD;
    if (card_is_jester(c)) return KIND_JESTER;
    switch (c) {
    case CARD_DRAGON: return KIND_DRAGON;
    case CARD_FAIRY: return KIND_FAIRY;
    case CARD_BOMB: return KIND_BOMB;
    case CARD_WEREWOLF: return KIND_WEREWOLF;
    case CARD_JUGGLER: return KIND_JUGGLER;
    case CARD_CLOUD: return KIND_CLOUD;
    case CARD_SHAPESHIFTER: return KIND_SHAPESHIFTER;
    default: return KIND_INVALID;
    }
}

static const char *const number_names[NUM_NUMBER_CARDS] = {
    "Blau 1",  "Blau 2",  "Blau 3",  "Blau 4",  "Blau 5",  "Blau 6",  "Blau 7",
    "Blau 8",  "Blau 9",  "Blau 10", "Blau 11", "Blau 12", "Blau 13",
    "Rot 1",   "Rot 2",   "Rot 3",   "Rot 4",   "Rot 5",   "Rot 6",   "Rot 7",
    "Rot 8",   "Rot 9",   "Rot 10",  "Rot 11",  "Rot 12",  "Rot 13",
    "Grün 1",  "Grün 2",  "Grün 3",  "Grün 4",  "Grün 5",  "Grün 6",  "Grün 7",
    "Grün 8",  "Grün 9",  "Grün 10", "Grün 11", "Grün 12", "Grün 13",
    "Gelb 1",  "Gelb 2",  "Gelb 3",  "Gelb 4",  "Gelb 5",  "Gelb 6",  "Gelb 7",
    "Gelb 8",  "Gelb 9",  "Gelb 10", "Gelb 11", "Gelb 12", "Gelb 13",
};

const char *card_name(Card c) {
    switch (card_kind(c)) {
    case KIND_NUMBER: return number_names[c];
    case KIND_WIZARD: return "Zauberer";
    case KIND_JESTER: return "Narr";
    case KIND_DRAGON: return "Drache";
    case KIND_FAIRY: return "Fee";
    case KIND_BOMB: return "Bombe";
    case KIND_WEREWOLF: return "Werwolf";
    case KIND_JUGGLER: return "Jongleur";
    case KIND_CLOUD: return "Wolke";
    case KIND_SHAPESHIFTER: return "Gestaltwandler";
    case KIND_INVALID: break;
    }
    return "?";
}

const char *suit_name(int suit) {
    static const char *const names[NUM_SUITS] = {"Blau", "Rot", "Grün", "Gelb"};
    return (suit >= 0 && suit < NUM_SUITS) ? names[suit] : "?";
}

CardSet cs_suit_mask(int suit) {
    if (suit < 0 || suit >= NUM_SUITS) return CARDSET_EMPTY;
    return ((((CardSet)1) << NUM_VALUES) - 1) << (suit * NUM_VALUES);
}
