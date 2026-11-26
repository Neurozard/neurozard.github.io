#include "core/card.h"
#include "test.h"

TEST(card_ids_unique_and_complete, "R-01/R-02") {
    /* Jede ID 0–66 gehört zu genau einer Karte; Art + (Farbe, Wert) bzw. Exemplar ist eindeutig. */
    int seen_number[NUM_SUITS][NUM_VALUES + 1] = {{0}};
    int kind_count[KIND_INVALID + 1] = {0};
    CardSet all = CARDSET_EMPTY;
    for (int i = 0; i < NUM_CARDS; i++) {
        Card c = (Card)i;
        CHECK(card_is_valid(c));
        CHECK(!cs_contains(all, c));
        all = cs_add(all, c);
        CardKind k = card_kind(c);
        CHECK(k != KIND_INVALID);
        kind_count[k]++;
        if (k == KIND_NUMBER) seen_number[card_suit(c)][card_value(c)]++;
    }
    CHECK(all == CARDSET_ALL);
    CHECK_EQ_INT(cs_count(all), 67);
    for (int s = 0; s < NUM_SUITS; s++)
        for (int v = 1; v <= NUM_VALUES; v++) CHECK_EQ_INT(seen_number[s][v], 1);
    CHECK_EQ_INT(kind_count[KIND_NUMBER], 52);
    CHECK_EQ_INT(kind_count[KIND_WIZARD], 4);
    CHECK_EQ_INT(kind_count[KIND_JESTER], 4);
    for (int k = KIND_DRAGON; k <= KIND_SHAPESHIFTER; k++) CHECK_EQ_INT(kind_count[k], 1);
    CHECK_EQ_INT(kind_count[KIND_INVALID], 0);
    CHECK(!card_is_valid(67));
    CHECK(!card_is_valid(CARD_NONE));
    CHECK_EQ_INT(card_kind(67), KIND_INVALID);
}

TEST(card_id_scheme, "R-02") {
    for (int s = 0; s < NUM_SUITS; s++)
        for (int v = 1; v <= NUM_VALUES; v++) {
            Card c = card_make(s, v);
            CHECK_EQ_INT(c, s * 13 + (v - 1));
            CHECK_EQ_INT(card_suit(c), s);
            CHECK_EQ_INT(card_value(c), v);
            CHECK(card_is_number(c));
            CHECK(!card_is_special(c));
        }
    CHECK_EQ_INT(card_make(SUIT_YELLOW, 10), 48);
    CHECK_EQ_INT(card_make(0, 0), CARD_NONE);
    CHECK_EQ_INT(card_make(0, 14), CARD_NONE);
    CHECK_EQ_INT(card_make(4, 1), CARD_NONE);
    CHECK_EQ_INT(card_make(-1, 1), CARD_NONE);

    for (Card c = 52; c <= 55; c++) {
        CHECK(card_is_wizard(c));
        CHECK(!card_is_number(c) && !card_is_special(c) && !card_is_jester(c));
        CHECK_EQ_INT(card_suit(c), SUIT_NONE);
        CHECK_EQ_INT(card_value(c), 0);
    }
    for (Card c = 56; c <= 59; c++) {
        CHECK(card_is_jester(c));
        CHECK(!card_is_number(c) && !card_is_special(c) && !card_is_wizard(c));
    }
    for (Card c = 60; c <= 66; c++) {
        CHECK(card_is_special(c));
        CHECK(!card_is_number(c) && !card_is_wizard(c) && !card_is_jester(c));
        CHECK_EQ_INT(card_suit(c), SUIT_NONE);
    }
    CHECK_EQ_INT(card_kind(60), KIND_DRAGON);
    CHECK_EQ_INT(card_kind(61), KIND_FAIRY);
    CHECK_EQ_INT(card_kind(62), KIND_BOMB);
    CHECK_EQ_INT(card_kind(63), KIND_WEREWOLF);
    CHECK_EQ_INT(card_kind(64), KIND_JUGGLER);
    CHECK_EQ_INT(card_kind(65), KIND_CLOUD);
    CHECK_EQ_INT(card_kind(66), KIND_SHAPESHIFTER);
    CHECK_EQ_STR(card_name(48), "Gelb 10");
    CHECK_EQ_STR(card_name(0), "Blau 1");
    CHECK_EQ_STR(card_name(66), "Gestaltwandler");
    CHECK_EQ_STR(card_name(99), "?");
}

TEST(cardset_basic_ops, "R-02") {
    CardSet s = CARDSET_EMPTY;
    CHECK(cs_is_empty(s));
    CHECK_EQ_INT(cs_count(s), 0);
    CHECK_EQ_INT(cs_first(s), CARD_NONE);
    s = cs_add(s, 0);
    s = cs_add(s, 63);
    s = cs_add(s, 64); /* über die 64-Bit-Grenze */
    s = cs_add(s, 66);
    s = cs_add(s, 66); /* doppelt hinzufügen ändert nichts */
    CHECK_EQ_INT(cs_count(s), 4);
    CHECK(cs_contains(s, 0) && cs_contains(s, 63) && cs_contains(s, 64) && cs_contains(s, 66));
    CHECK(!cs_contains(s, 1) && !cs_contains(s, 65));
    s = cs_remove(s, 63);
    s = cs_remove(s, 63); /* doppelt entfernen ändert nichts */
    CHECK_EQ_INT(cs_count(s), 3);
    CHECK(!cs_contains(s, 63));
    /* Ungültige IDs werden ignoriert. */
    CHECK(cs_add(s, 67) == s);
    CHECK(cs_add(s, CARD_NONE) == s);
    CHECK(!cs_contains(CARDSET_ALL, 67));
    CHECK(!cs_contains(CARDSET_ALL, CARD_NONE));
}

TEST(cardset_iteration, "R-02") {
    CardSet s = cs_add(cs_add(cs_add(cs_add(CARDSET_EMPTY, 66), 5), 64), 63);
    Card expected[] = {5, 63, 64, 66};
    int n = 0;
    Card c;
    CS_FOREACH(c, s) {
        if (n < 4) CHECK_EQ_INT(c, expected[n]);
        n++;
    }
    CHECK_EQ_INT(n, 4);
    CHECK_EQ_INT(cs_count(s), 4); /* Original unverändert */

    n = 0;
    CS_FOREACH(c, CARDSET_ALL) {
        CHECK_EQ_INT(c, n);
        n++;
    }
    CHECK_EQ_INT(n, 67);

    n = 0;
    CS_FOREACH(c, CARDSET_EMPTY) n++;
    CHECK_EQ_INT(n, 0);

    CardSet p = cs_add(cs_add(CARDSET_EMPTY, 64), 3);
    CHECK_EQ_INT(cs_pop_first(&p), 3);
    CHECK_EQ_INT(cs_pop_first(&p), 64);
    CHECK_EQ_INT(cs_pop_first(&p), CARD_NONE);
    CHECK(cs_is_empty(p));
}

TEST(cardset_suit_mask, "R-02") {
    CardSet all_suits = CARDSET_EMPTY;
    for (int s = 0; s < NUM_SUITS; s++) {
        CardSet m = cs_suit_mask(s);
        CHECK_EQ_INT(cs_count(m), 13);
        Card c;
        CS_FOREACH(c, m) CHECK_EQ_INT(card_suit(c), s);
        CHECK((all_suits & m) == 0);
        all_suits |= m;
    }
    CHECK_EQ_INT(cs_count(all_suits), 52);
    CHECK(cs_suit_mask(4) == CARDSET_EMPTY);
    CHECK(cs_suit_mask(-1) == CARDSET_EMPTY);
}

int main(void) {
    RUN(card_ids_unique_and_complete);
    RUN(card_id_scheme);
    RUN(cardset_basic_ops);
    RUN(cardset_iteration);
    RUN(cardset_suit_mask);
    return test_report();
}
