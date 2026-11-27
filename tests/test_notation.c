#include "notation/card_notation.h"
#include "test.h"

static NotationError parse(const char *s, CardToken *t) { return notation_parse_card(s, t); }

TEST(roundtrip_all_cards, "N-02/N-03/N-04/N-07") {
    /* Jede Karte: formatieren → parsen → gleiche Karte (W/N: kanonisches Exemplar). */
    for (int i = 0; i < NUM_CARDS; i++) {
        Card c = (Card)i;
        char buf[CARD_TOKEN_MAX];
        CHECK_EQ_INT(notation_format_card(c, buf, sizeof buf), NOTE_OK);
        CardToken t;
        CHECK_EQ_INT(parse(buf, &t), NOTE_OK);
        Card expect = card_is_wizard(c) ? CARD_WIZARD_FIRST
                    : card_is_jester(c) ? CARD_JESTER_FIRST
                                        : c;
        CHECK_EQ_INT(t.card, expect);
        CHECK_EQ_INT(t.mod, MOD_NONE);
        /* … und erneut formatieren ergibt denselben Text. */
        char buf2[CARD_TOKEN_MAX];
        CHECK_EQ_INT(notation_format_token(&t, buf2, sizeof buf2), NOTE_OK);
        CHECK_EQ_STR(buf2, buf);
    }
}

TEST(roundtrip_played_tokens, "N-05/N-07") {
    const char *tokens[] = {"JO:b", "JO:r", "JO:g", "JO:y", "WO:b", "WO:r",
                            "WO:g", "WO:y", "GW:W", "GW:N"};
    for (size_t i = 0; i < sizeof tokens / sizeof *tokens; i++) {
        CardToken t;
        CHECK_EQ_INT(parse(tokens[i], &t), NOTE_OK);
        char buf[CARD_TOKEN_MAX];
        CHECK_EQ_INT(notation_format_token(&t, buf, sizeof buf), NOTE_OK);
        CHECK_EQ_STR(buf, tokens[i]);
    }
    CardToken t;
    CHECK_EQ_INT(parse("JO:r", &t), NOTE_OK);
    CHECK(t.card == CARD_JUGGLER && t.mod == MOD_SUIT && t.suit == SUIT_RED);
    CHECK_EQ_INT(parse("WO:g", &t), NOTE_OK);
    CHECK(t.card == CARD_CLOUD && t.mod == MOD_SUIT && t.suit == SUIT_GREEN);
    CHECK_EQ_INT(parse("GW:W", &t), NOTE_OK);
    CHECK(t.card == CARD_SHAPESHIFTER && t.mod == MOD_AS_WIZARD);
    CHECK_EQ_INT(parse("GW:N", &t), NOTE_OK);
    CHECK(t.card == CARD_SHAPESHIFTER && t.mod == MOD_AS_JESTER);
    CHECK_EQ_INT(parse("GW", &t), NOTE_OK);
    CHECK(t.card == CARD_SHAPESHIFTER && t.mod == MOD_NONE && t.suit == SUIT_NONE);
}

TEST(case_insensitive, "N-01") {
    struct { const char *in; Card card; } cases[] = {
        {"y10", 48}, {"Y10", 48}, {"b1", 0}, {"B13", 12}, {"R7", 19}, {"g13", 38},
        {"w", CARD_WIZARD_FIRST}, {"n", CARD_JESTER_FIRST}, {"d", CARD_DRAGON},
        {"f", CARD_FAIRY}, {"b", CARD_BOMB}, {"ww", CARD_WEREWOLF}, {"Ww", CARD_WEREWOLF},
        {"jo", CARD_JUGGLER}, {"wO", CARD_CLOUD}, {"gw", CARD_SHAPESHIFTER},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        CardToken t;
        CHECK_EQ_INT(parse(cases[i].in, &t), NOTE_OK);
        CHECK_EQ_INT(t.card, cases[i].card);
    }
    CardToken t;
    CHECK_EQ_INT(parse("jo:R", &t), NOTE_OK);
    CHECK(t.card == CARD_JUGGLER && t.suit == SUIT_RED);
    CHECK_EQ_INT(parse("gw:n", &t), NOTE_OK);
    CHECK(t.mod == MOD_AS_JESTER);
    CHECK_EQ_INT(parse("Gw:w", &t), NOTE_OK);
    CHECK(t.mod == MOD_AS_WIZARD);
}

TEST(invalid_tokens_rejected, "N-06") {
    struct { const char *in; NotationError err; } cases[] = {
        {"", NOTE_ERR_EMPTY},
        {"x", NOTE_ERR_UNKNOWN},
        {"b0", NOTE_ERR_BAD_VALUE},
        {"b14", NOTE_ERR_BAD_VALUE},
        {"b01", NOTE_ERR_BAD_VALUE},
        {"r100", NOTE_ERR_BAD_VALUE},
        {"y1x", NOTE_ERR_BAD_VALUE},
        {"g-1", NOTE_ERR_BAD_VALUE},
        {"r", NOTE_ERR_BAD_VALUE},
        {"g", NOTE_ERR_BAD_VALUE},
        {"y", NOTE_ERR_BAD_VALUE},
        {"WWW", NOTE_ERR_UNKNOWN},
        {"JOO", NOTE_ERR_UNKNOWN},
        {"Zauberer", NOTE_ERR_UNKNOWN},
        {" b1", NOTE_ERR_UNKNOWN},
        {"b1 ", NOTE_ERR_BAD_VALUE},
        {":r", NOTE_ERR_UNKNOWN},
        {"JO:", NOTE_ERR_BAD_SUFFIX},
        {"JO:x", NOTE_ERR_BAD_SUFFIX},
        {"JO:rr", NOTE_ERR_BAD_SUFFIX},
        {"JO:W", NOTE_ERR_BAD_SUFFIX},
        {"WO:N", NOTE_ERR_BAD_SUFFIX},
        {"GW:r", NOTE_ERR_BAD_SUFFIX},
        {"GW:WW", NOTE_ERR_BAD_SUFFIX},
        {"GW:", NOTE_ERR_BAD_SUFFIX},
        {"W:r", NOTE_ERR_BAD_SUFFIX},
        {"D:W", NOTE_ERR_BAD_SUFFIX},
        {"WW:r", NOTE_ERR_BAD_SUFFIX},
        {"b5:r", NOTE_ERR_BAD_SUFFIX},
        {"b14:r", NOTE_ERR_BAD_VALUE},
        {"JO:r:g", NOTE_ERR_BAD_SUFFIX},
        {"\xc3\xa4", NOTE_ERR_UNKNOWN},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        CardToken t = {.card = 7, .mod = MOD_NONE, .suit = SUIT_NONE};
        NotationError e = parse(cases[i].in, &t);
        if (e != cases[i].err)
            TEST_FAIL_AT("Token \"%s\": Fehler %d erwartet, %d erhalten", cases[i].in,
                         cases[i].err, e);
        test_checks_total++;
        CHECK_EQ_INT(t.card, 7); /* Ausgabe bei Fehler unverändert */
    }
    CardToken t;
    CHECK_EQ_INT(notation_parse_card(NULL, &t), NOTE_ERR_NULL);
    CHECK_EQ_INT(notation_parse_card("b1", NULL), NOTE_ERR_NULL);
    /* Längenbegrenzte Variante: nur die ersten len Zeichen zählen. */
    CHECK_EQ_INT(notation_parse_card_n("b12 rest", 3, &t), NOTE_OK);
    CHECK_EQ_INT(t.card, 11);
    CHECK_EQ_INT(notation_parse_card_n("b1\0x", 4, &t), NOTE_ERR_UNKNOWN);
    CHECK_EQ_INT(notation_parse_card_n("b1", 0, &t), NOTE_ERR_EMPTY);
}

TEST(formatter_errors, "N-06/N-07") {
    char buf[CARD_TOKEN_MAX];
    CHECK_EQ_INT(notation_format_card(67, buf, sizeof buf), NOTE_ERR_INVALID);
    CHECK_EQ_INT(notation_format_card(CARD_NONE, buf, sizeof buf), NOTE_ERR_INVALID);
    CHECK_EQ_INT(notation_format_card(48, buf, 3), NOTE_ERR_BUFFER); /* "y10" braucht 4 */
    CHECK_EQ_INT(notation_format_card(48, buf, 4), NOTE_OK);
    CHECK_EQ_STR(buf, "y10");
    CHECK_EQ_INT(notation_format_card(48, buf, 0), NOTE_ERR_BUFFER);
    CHECK_EQ_INT(notation_format_card(48, NULL, 8), NOTE_ERR_NULL);
    CardToken bad1 = {.card = CARD_DRAGON, .mod = MOD_SUIT, .suit = SUIT_RED};
    CHECK_EQ_INT(notation_format_token(&bad1, buf, sizeof buf), NOTE_ERR_INVALID);
    CardToken bad2 = {.card = CARD_JUGGLER, .mod = MOD_SUIT, .suit = SUIT_NONE};
    CHECK_EQ_INT(notation_format_token(&bad2, buf, sizeof buf), NOTE_ERR_INVALID);
    CardToken bad3 = {.card = CARD_CLOUD, .mod = MOD_AS_WIZARD, .suit = SUIT_NONE};
    CHECK_EQ_INT(notation_format_token(&bad3, buf, sizeof buf), NOTE_ERR_INVALID);
    CardToken bad4 = {.card = CARD_SHAPESHIFTER, .mod = (CardMod)42, .suit = SUIT_NONE};
    CHECK_EQ_INT(notation_format_token(&bad4, buf, sizeof buf), NOTE_ERR_INVALID);
    CHECK_EQ_INT(notation_format_token(NULL, buf, sizeof buf), NOTE_ERR_NULL);
    for (int e = NOTE_OK; e <= NOTE_ERR_INVALID; e++)
        CHECK(notation_strerror((NotationError)e)[0] != '\0');
}

TEST(pick_copy, "N-03") {
    CardSet avail = CARDSET_ALL;
    CHECK_EQ_INT(notation_pick_copy(CARD_WIZARD_FIRST, avail), 52);
    avail = cs_remove(cs_remove(avail, 52), 53);
    CHECK_EQ_INT(notation_pick_copy(CARD_WIZARD_FIRST, avail), 54);
    CHECK_EQ_INT(notation_pick_copy(55, avail), 54); /* jedes Exemplar ist gleichwertig */
    avail = cs_remove(cs_remove(avail, 54), 55);
    CHECK_EQ_INT(notation_pick_copy(CARD_WIZARD_FIRST, avail), CARD_NONE);
    CHECK_EQ_INT(notation_pick_copy(CARD_JESTER_FIRST, cs_add(CARDSET_EMPTY, 59)), 59);
    CHECK_EQ_INT(notation_pick_copy(48, avail), 48);
    CHECK_EQ_INT(notation_pick_copy(48, cs_remove(avail, 48)), CARD_NONE);
    CHECK_EQ_INT(notation_pick_copy(67, avail), CARD_NONE);
}

int main(void) {
    RUN(roundtrip_all_cards);
    RUN(roundtrip_played_tokens);
    RUN(case_insensitive);
    RUN(invalid_tokens_rejected);
    RUN(formatter_errors);
    RUN(pick_copy);
    return test_report();
}
