#include "notation/card_notation.h"

#include <string.h>

static const char suit_letters[NUM_SUITS] = {'b', 'r', 'g', 'y'};

static char lower(char ch) { return (ch >= 'A' && ch <= 'Z') ? (char)(ch - 'A' + 'a') : ch; }

static int suit_from_letter(char ch) {
    switch (lower(ch)) {
    case 'b': return SUIT_BLUE;
    case 'r': return SUIT_RED;
    case 'g': return SUIT_GREEN;
    case 'y': return SUIT_YELLOW;
    default: return -1;
    }
}

/* Vergleicht s[0..len) ohne Rücksicht auf Groß-/Kleinschreibung mit dem Kleinbuchstaben-Wort w. */
static int eq_ci(const char *s, size_t len, const char *w) {
    size_t n = strlen(w);
    if (n != len) return 0;
    for (size_t i = 0; i < n; i++)
        if (lower(s[i]) != w[i]) return 0;
    return 1;
}

static NotationError parse_number_card(const char *s, size_t len, CardToken *out) {
    int suit = suit_from_letter(s[0]);
    if (suit < 0) return NOTE_ERR_UNKNOWN;
    const char *d = s + 1;
    size_t nd = len - 1;
    if (nd == 0 || nd > 2) return NOTE_ERR_BAD_VALUE;
    for (size_t i = 0; i < nd; i++)
        if (d[i] < '0' || d[i] > '9') return NOTE_ERR_BAD_VALUE;
    if (d[0] == '0') return NOTE_ERR_BAD_VALUE; /* b0, b01 */
    int value = d[0] - '0';
    if (nd == 2) value = value * 10 + (d[1] - '0');
    Card c = card_make(suit, value);
    if (c == CARD_NONE) return NOTE_ERR_BAD_VALUE;
    out->card = c;
    out->mod = MOD_NONE;
    out->suit = SUIT_NONE;
    return NOTE_OK;
}

NotationError notation_parse_card_n(const char *s, size_t len, CardToken *out) {
    if (!s || !out) return NOTE_ERR_NULL;
    if (len == 0) return NOTE_ERR_EMPTY;
    for (size_t i = 0; i < len; i++)
        if (s[i] == '\0') return NOTE_ERR_UNKNOWN; /* eingebettetes NUL */

    /* Basis und Zusatz an ':' trennen. */
    const char *colon = memchr(s, ':', len);
    size_t base_len = colon ? (size_t)(colon - s) : len;
    const char *suf = colon ? colon + 1 : NULL;
    size_t suf_len = colon ? len - base_len - 1 : 0;
    if (base_len == 0) return NOTE_ERR_UNKNOWN;

    CardToken t = {.card = CARD_NONE, .mod = MOD_NONE, .suit = SUIT_NONE};

    if (eq_ci(s, base_len, "w")) t.card = CARD_WIZARD_FIRST;
    else if (eq_ci(s, base_len, "n")) t.card = CARD_JESTER_FIRST;
    else if (eq_ci(s, base_len, "d")) t.card = CARD_DRAGON;
    else if (eq_ci(s, base_len, "f")) t.card = CARD_FAIRY;
    else if (eq_ci(s, base_len, "b")) t.card = CARD_BOMB;
    else if (eq_ci(s, base_len, "ww")) t.card = CARD_WEREWOLF;
    else if (eq_ci(s, base_len, "jo")) t.card = CARD_JUGGLER;
    else if (eq_ci(s, base_len, "wo")) t.card = CARD_CLOUD;
    else if (eq_ci(s, base_len, "gw")) t.card = CARD_SHAPESHIFTER;
    else {
        if (colon) {
            /* Zusatz bei Zahlenkarte nicht erlaubt; Basis muss trotzdem gültig sein. */
            CardToken tmp;
            NotationError e = parse_number_card(s, base_len, &tmp);
            return e == NOTE_OK ? NOTE_ERR_BAD_SUFFIX : e;
        }
        NotationError e = parse_number_card(s, base_len, &t);
        if (e != NOTE_OK) return e;
        *out = t;
        return NOTE_OK;
    }

    if (colon) {
        if (suf_len != 1) return NOTE_ERR_BAD_SUFFIX;
        if (t.card == CARD_JUGGLER || t.card == CARD_CLOUD) {
            int suit = suit_from_letter(suf[0]);
            if (suit < 0) return NOTE_ERR_BAD_SUFFIX;
            t.mod = MOD_SUIT;
            t.suit = (Suit)suit;
        } else if (t.card == CARD_SHAPESHIFTER) {
            char ch = lower(suf[0]);
            if (ch == 'w') t.mod = MOD_AS_WIZARD;
            else if (ch == 'n') t.mod = MOD_AS_JESTER;
            else return NOTE_ERR_BAD_SUFFIX;
        } else {
            return NOTE_ERR_BAD_SUFFIX;
        }
    }
    *out = t;
    return NOTE_OK;
}

NotationError notation_parse_card(const char *s, CardToken *out) {
    if (!s || !out) return NOTE_ERR_NULL;
    return notation_parse_card_n(s, strlen(s), out);
}

static NotationError put(char *buf, size_t cap, const char *text) {
    size_t n = strlen(text);
    if (n + 1 > cap) return NOTE_ERR_BUFFER;
    memcpy(buf, text, n + 1);
    return NOTE_OK;
}

NotationError notation_format_token(const CardToken *tok, char *buf, size_t cap) {
    if (!tok || !buf) return NOTE_ERR_NULL;
    if (cap > 0) buf[0] = '\0';
    Card c = tok->card;
    if (!card_is_valid(c)) return NOTE_ERR_INVALID;

    char tmp[CARD_TOKEN_MAX];
    switch (tok->mod) {
    case MOD_NONE: break;
    case MOD_SUIT:
        if ((c != CARD_JUGGLER && c != CARD_CLOUD) || (int)tok->suit < 0 || (int)tok->suit >= (int)NUM_SUITS)
            return NOTE_ERR_INVALID;
        tmp[0] = c == CARD_JUGGLER ? 'J' : 'W';
        tmp[1] = 'O';
        tmp[2] = ':';
        tmp[3] = suit_letters[tok->suit];
        tmp[4] = '\0';
        return put(buf, cap, tmp);
    case MOD_AS_WIZARD:
    case MOD_AS_JESTER:
        if (c != CARD_SHAPESHIFTER) return NOTE_ERR_INVALID;
        return put(buf, cap, tok->mod == MOD_AS_WIZARD ? "GW:W" : "GW:N");
    default: return NOTE_ERR_INVALID;
    }

    switch (card_kind(c)) {
    case KIND_NUMBER: {
        int v = card_value(c);
        unsigned suit = (unsigned)c / NUM_VALUES; /* 0–3, da Zahlenkarte */
        size_t i = 0;
        tmp[i++] = suit_letters[suit % NUM_SUITS];
        if (v >= 10) tmp[i++] = (char)('0' + v / 10);
        tmp[i++] = (char)('0' + v % 10);
        tmp[i] = '\0';
        return put(buf, cap, tmp);
    }
    case KIND_WIZARD: return put(buf, cap, "W");
    case KIND_JESTER: return put(buf, cap, "N");
    case KIND_DRAGON: return put(buf, cap, "D");
    case KIND_FAIRY: return put(buf, cap, "F");
    case KIND_BOMB: return put(buf, cap, "B");
    case KIND_WEREWOLF: return put(buf, cap, "WW");
    case KIND_JUGGLER: return put(buf, cap, "JO");
    case KIND_CLOUD: return put(buf, cap, "WO");
    case KIND_SHAPESHIFTER: return put(buf, cap, "GW");
    case KIND_INVALID: break;
    }
    return NOTE_ERR_INVALID;
}

NotationError notation_format_card(Card c, char *buf, size_t cap) {
    CardToken t = {.card = c, .mod = MOD_NONE, .suit = SUIT_NONE};
    return notation_format_token(&t, buf, cap);
}

Card notation_pick_copy(Card c, CardSet available) {
    if (!card_is_valid(c)) return CARD_NONE;
    Card first = c, count = 1;
    if (card_is_wizard(c)) first = CARD_WIZARD_FIRST, count = NUM_WIZARDS;
    else if (card_is_jester(c)) first = CARD_JESTER_FIRST, count = NUM_JESTERS;
    for (Card i = 0; i < count; i++)
        if (cs_contains(available, (Card)(first + i))) return (Card)(first + i);
    return CARD_NONE;
}

const char *notation_strerror(NotationError e) {
    switch (e) {
    case NOTE_OK: return "ok";
    case NOTE_ERR_NULL: return "interner Fehler: NULL-Zeiger";
    case NOTE_ERR_EMPTY: return "leere Eingabe";
    case NOTE_ERR_UNKNOWN: return "unbekannte Karte";
    case NOTE_ERR_BAD_VALUE: return "ungültiger Kartenwert (erlaubt: 1–13)";
    case NOTE_ERR_BAD_SUFFIX: return "ungültiger Zusatz (erlaubt: JO:b/r/g/y, WO:b/r/g/y, GW:W/N)";
    case NOTE_ERR_BUFFER: return "Ausgabepuffer zu klein";
    case NOTE_ERR_INVALID: return "ungültige Karte";
    }
    return "unbekannter Fehler";
}
