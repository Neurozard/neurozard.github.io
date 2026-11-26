#include "notation/round_notation.h"

#include <string.h>

static const char suit_char[NUM_SUITS] = {'b', 'r', 'g', 'y'};

static int is_space(char c) { return c == ' ' || c == '\t' || c == ','; }

static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

/* --- Aktionen ---------------------------------------------------------------- */

NotationError notation_parse_action(const RoundState *s, const char *tok, Action *out) {
    if (!s || !tok || !out) return NOTE_ERR_NULL;
    size_t len = strlen(tok);
    if (len == 0) return NOTE_ERR_EMPTY;

    switch (s->phase) {
    case PHASE_PLAY: {
        CardToken t;
        NotationError e = notation_parse_card(tok, &t);
        if (e != NOTE_OK) return e;
        Card c = t.card;
        if (c == CARD_JUGGLER || c == CARD_CLOUD) {
            if (t.mod != MOD_SUIT) return NOTE_ERR_BAD_SUFFIX;
            *out = act_play(c, t.suit);
        } else if (c == CARD_SHAPESHIFTER) {
            if (t.mod == MOD_AS_WIZARD) *out = act_play(c, GW_AS_WIZARD);
            else if (t.mod == MOD_AS_JESTER) *out = act_play(c, GW_AS_JESTER);
            else return NOTE_ERR_BAD_SUFFIX;
        } else {
            *out = act_play(c, 0);
        }
        *out = action_canonical(*out);
        return NOTE_OK;
    }
    case PHASE_JUGGLER_PASS: {
        CardToken t;
        NotationError e = notation_parse_card(tok, &t);
        if (e != NOTE_OK) return e;
        if (t.mod != MOD_NONE) return NOTE_ERR_BAD_SUFFIX;
        *out = action_canonical(act_pass(t.card));
        return NOTE_OK;
    }
    case PHASE_BIDDING: {
        if (len > 2) return NOTE_ERR_BAD_VALUE;
        int v = 0;
        for (size_t i = 0; i < len; i++) {
            if (tok[i] < '0' || tok[i] > '9') return NOTE_ERR_BAD_VALUE;
            v = v * 10 + (tok[i] - '0');
        }
        if (v >= ACT_BID_COUNT) return NOTE_ERR_BAD_VALUE;
        *out = act_bid(v);
        return NOTE_OK;
    }
    case PHASE_TRUMP_CHOICE:
    case PHASE_WEREWOLF_CHOICE: {
        if (len == 1) {
            for (int su = 0; su < NUM_SUITS; su++)
                if (lower(tok[0]) == suit_char[su]) { *out = act_trump(su); return NOTE_OK; }
            if (tok[0] == '-') { *out = act_trump(TRUMP_ARG_NONE); return NOTE_OK; }
            return NOTE_ERR_UNKNOWN;
        }
        if (len == 4 && lower(tok[0]) == 'n' && lower(tok[1]) == 'o' && lower(tok[2]) == 'n' &&
            lower(tok[3]) == 'e') {
            *out = act_trump(TRUMP_ARG_NONE);
            return NOTE_OK;
        }
        return NOTE_ERR_UNKNOWN;
    }
    case PHASE_CLOUD_ADJUST:
        if (len == 2 && tok[1] == '1' && (tok[0] == '+' || tok[0] == '-')) {
            *out = act_cloud(tok[0] == '+' ? 1 : -1);
            return NOTE_OK;
        }
        return NOTE_ERR_UNKNOWN;
    default:
        return NOTE_ERR_UNKNOWN;
    }
}

NotationError notation_format_action(Action a, char *buf, size_t cap) {
    if (!buf || cap == 0) return NOTE_ERR_NULL;
    switch (a.type) {
    case ACT_PLAY: {
        CardToken t = {.card = (Card)a.card, .mod = MOD_NONE, .suit = SUIT_NONE};
        if (a.card == CARD_JUGGLER || a.card == CARD_CLOUD) {
            if (a.arg < 0 || a.arg >= NUM_SUITS) return NOTE_ERR_INVALID;
            t.mod = MOD_SUIT;
            t.suit = (Suit)a.arg;
        } else if (a.card == CARD_SHAPESHIFTER) {
            if (a.arg != GW_AS_WIZARD && a.arg != GW_AS_JESTER) return NOTE_ERR_INVALID;
            t.mod = a.arg == GW_AS_WIZARD ? MOD_AS_WIZARD : MOD_AS_JESTER;
        }
        return notation_format_token(&t, buf, cap);
    }
    case ACT_PASS: return notation_format_card((Card)a.card, buf, cap);
    case ACT_BID: {
        if (a.arg < 0 || a.arg > 20) return NOTE_ERR_INVALID;
        int n = snprintf(buf, cap, "%d", a.arg);
        return (n < 0 || (size_t)n >= cap) ? NOTE_ERR_BUFFER : NOTE_OK;
    }
    case ACT_TRUMP: {
        const char *t;
        char one[2] = {0, 0};
        if (a.arg == TRUMP_ARG_NONE) t = "none";
        else if (a.arg >= 0 && a.arg < NUM_SUITS) { one[0] = suit_char[a.arg]; t = one; }
        else return NOTE_ERR_INVALID;
        if (strlen(t) + 1 > cap) return NOTE_ERR_BUFFER;
        strcpy(buf, t);
        return NOTE_OK;
    }
    case ACT_CLOUD: {
        if (a.arg != 1 && a.arg != -1) return NOTE_ERR_INVALID;
        if (cap < 3) return NOTE_ERR_BUFFER;
        strcpy(buf, a.arg == 1 ? "+1" : "-1");
        return NOTE_OK;
    }
    default:
        return NOTE_ERR_INVALID;
    }
}

/* --- Aufbau aus Notation ----------------------------------------------------- */

SetupStatus round_setup_notation(RoundState *s, const RuleConfig *cfg, int round, int dealer,
                                 const char *hands_str, const char *trump_str) {
    if (!s || !cfg || !hands_str) return SETUP_ERR_NULL;
    int n = cfg->players;
    if (n < MIN_PLAYERS || n > MAX_PLAYERS) return SETUP_ERR_PLAYERS;
    CardSet avail = rule_deck(cfg);
    CardSet hands[MAX_PLAYERS] = {0};

    const char *p = hands_str;
    for (int pl = 0; pl < n; pl++) {
        for (;;) {
            while (*p && is_space(*p)) p++;
            if (*p == '|' || *p == '\0') break;
            const char *start = p;
            while (*p && !is_space(*p) && *p != '|') p++;
            CardToken t;
            if (notation_parse_card_n(start, (size_t)(p - start), &t) != NOTE_OK || t.mod != MOD_NONE)
                return SETUP_ERR_NOTATION;
            Card c = notation_pick_copy(t.card, avail);
            if (c == CARD_NONE) return SETUP_ERR_HANDS;
            avail = cs_remove(avail, c);
            hands[pl] = cs_add(hands[pl], c);
        }
        if (*p == '|') p++;
        else if (pl < n - 1) return SETUP_ERR_NOTATION; /* zu wenige Hände */
    }
    while (*p && is_space(*p)) p++;
    if (*p) return SETUP_ERR_NOTATION; /* überzählige Hände */

    Card trump = CARD_NONE;
    if (trump_str) {
        while (*trump_str && is_space(*trump_str)) trump_str++;
        size_t len = strlen(trump_str);
        while (len > 0 && is_space(trump_str[len - 1])) len--;
        if (len > 0 && !(len == 1 && trump_str[0] == '-')) {
            CardToken t;
            if (notation_parse_card_n(trump_str, len, &t) != NOTE_OK || t.mod != MOD_NONE)
                return SETUP_ERR_NOTATION;
            trump = notation_pick_copy(t.card, avail);
            if (trump == CARD_NONE) return SETUP_ERR_TRUMP;
        }
    }
    return round_setup(s, cfg, round, dealer, hands, trump);
}

/* --- Ausgabe ----------------------------------------------------------------- */

static void print_card(FILE *f, Card c) {
    char b[CARD_TOKEN_MAX];
    if (notation_format_card(c, b, sizeof b) == NOTE_OK) fputs(b, f);
    else fputs("??", f);
}

static void print_set(FILE *f, CardSet set) {
    Card c;
    int first = 1;
    CS_FOREACH(c, set) {
        if (!first) fputc(' ', f);
        first = 0;
        print_card(f, c);
    }
    if (first) fputc('-', f);
}

void round_print(const RoundState *s, FILE *f) {
    int n = s->cfg.players;
    fprintf(f, "Runde %d, Geber %d, Phase %s", s->round, s->dealer, phase_name(s->phase));
    if (s->phase != PHASE_ROUND_OVER) fprintf(f, ", am Zug: Spieler %d", s->current);
    fputc('\n', f);

    fputs("Trumpfkarte: ", f);
    if (card_is_valid(s->trump_card)) print_card(f, s->trump_card);
    else fputc('-', f);
    if (s->werewolf_player != NO_PLAYER) fprintf(f, " (Werwolf-Tausch, Besitzer %d)", s->werewolf_player);
    fputs(", Trumpf: ", f);
    if (s->trump == SUIT_NONE) fputs("keiner", f);
    else fputc(suit_char[s->trump], f);
    fputc('\n', f);

    for (int p = 0; p < n; p++) {
        fprintf(f, "  Spieler %d%s: ", p, p == s->dealer ? " (Geber)" : "");
        print_set(f, s->hands[p]);
        if (s->phase == PHASE_BIDDING && p >= 0) {
            int made = ((p - (s->dealer + 1) + n) % n) < s->bids_made;
            if (made) fprintf(f, "   Ansage %d", s->bids[p]);
        } else if (s->phase > PHASE_BIDDING) {
            fprintf(f, "   Ansage %d, Stiche %d", s->bids[p], s->tricks_won[p]);
        }
        fputc('\n', f);
    }
    fprintf(f, "  Stiche gespielt: %d/%d (davon Bombe: %d)\n", s->tricks_played, s->round, s->bomb_tricks);
    if (s->trick_len > 0) {
        fprintf(f, "  Stich (Eröffner %d): ", s->leader);
        for (int i = 0; i < s->trick_len; i++) {
            char b[CARD_TOKEN_MAX];
            Card c = s->trick_card[i];
            Action a = act_play(c, s->trick_var[i]);
            if (notation_format_action(a, b, sizeof b) == NOTE_OK) fputs(b, f);
            fprintf(f, "[%d] ", (s->leader + i) % n);
        }
        fprintf(f, "  Farbe: ");
        if (s->trick_suit == SUIT_NONE) fputc('-', f);
        else fputc(suit_char[s->trick_suit], f);
        if (s->trick_free) fputs(" (frei)", f);
        fputc('\n', f);
    }
    if (s->phase == PHASE_JUGGLER_PASS || s->phase == PHASE_CLOUD_ADJUST)
        fprintf(f, "  Nächster Eröffner: %d\n", s->leader);
    fputs("  Gespielt: ", f);
    print_set(f, s->played);
    fputc('\n', f);
}
