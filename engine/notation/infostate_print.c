/* Lesbare Ausgabe des Informationszustands (Kurznotation). Spieler heißen p1 … pN (Sitz 0 = p1). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "core/infostate.h"
#include "notation/card_notation.h"
#include "notation/round_notation.h"

typedef struct {
    char *buf;
    size_t cap, len; /* len zählt auch, was nicht mehr hineinpasst */
} Sink;

static void put(Sink *k, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    size_t room = k->len < k->cap ? k->cap - k->len : 0;
    int n = vsnprintf(k->buf ? k->buf + (k->len < k->cap ? k->len : 0) : NULL, room, fmt, ap);
    va_end(ap);
    if (n > 0) k->len += (size_t)n;
}

static void put_card(Sink *k, Card c) {
    char b[CARD_TOKEN_MAX];
    if (c == CARD_UNKNOWN) put(k, "?");
    else if (notation_format_card(c, b, sizeof b) == NOTE_OK) put(k, "%s", b);
    else put(k, "??");
}

static void put_set(Sink *k, CardSet set) {
    Card c;
    bool first = true;
    CS_FOREACH(c, set) {
        if (!first) put(k, " ");
        first = false;
        put_card(k, c);
    }
    if (first) put(k, "-");
}

static const char *phase_de(int phase) {
    switch (phase) {
    case PHASE_TRUMP_CHOICE: return "Trumpfwahl des Gebers";
    case PHASE_WEREWOLF_CHOICE: return "Trumpfwahl des Werwolf-Besitzers";
    case PHASE_BIDDING: return "Ansage";
    case PHASE_PLAY: return "Stich";
    case PHASE_JUGGLER_PASS: return "Jongleur-Weitergabe";
    case PHASE_CLOUD_ADJUST: return "Wolke: Ansage ändern";
    case PHASE_ROUND_OVER: return "Runde beendet";
    }
    return "?";
}

size_t infostate_format(const InfoState *is, char *buf, size_t cap) {
    Sink sk = {buf, cap, 0}, *k = &sk;
    int n = is->cfg.players;
    if (buf && cap) buf[0] = 0;

    put(k, "Runde %d, Geber p%d, Phase: %s", is->round, is->dealer + 1, phase_de(is->phase));
    if (is->phase != PHASE_ROUND_OVER) put(k, ", am Zug: p%d%s", is->current + 1, is->current == is->me ? " (du)" : "");
    put(k, "\n");

    put(k, "Trumpf: ");
    if (is->trump != SUIT_NONE) put(k, "%s", suit_name(is->trump));
    else if (is->phase == PHASE_TRUMP_CHOICE || is->phase == PHASE_WEREWOLF_CHOICE) put(k, "noch nicht gewählt");
    else put(k, "keiner");
    if (card_is_valid(is->trump_card)) {
        put(k, "  (aufgedeckt: ");
        put_card(k, is->trump_card);
        put(k, ")");
    }
    if (is->werewolf_player != NO_PLAYER)
        put(k, "  Werwolf-Tausch durch p%d", is->werewolf_player + 1);
    put(k, "\n");

    put(k, "Hand (p%d): ", is->me + 1);
    put_set(k, is->hand);
    put(k, "\n");

    put(k, "Ansagen:");
    for (int p = 0; p < n; p++) {
        int pos = (p - (is->dealer + 1) + n) % n;
        bool made = is->phase > PHASE_BIDDING || (is->phase == PHASE_BIDDING && pos < is->bids_made);
        if (made) put(k, " p%d=%d", p + 1, is->bids[p]);
        else put(k, " p%d=-", p + 1);
    }
    put(k, "\nStiche: ");
    for (int p = 0; p < n; p++) put(k, " p%d=%d", p + 1, is->tricks_won[p]);
    put(k, "   (gespielt %d/%d", is->tricks_played, is->round);
    if (is->bomb_tricks) put(k, ", davon Bombe %d", is->bomb_tricks);
    put(k, ")\n");

    if (is->trick_len > 0) {
        put(k, "Laufender Stich:");
        for (int i = 0; i < is->trick_len; i++) {
            char b[CARD_TOKEN_MAX];
            Action a = act_play(is->trick_card[i], is->trick_var[i]);
            if (notation_format_action(a, b, sizeof b) != NOTE_OK) strcpy(b, "??");
            put(k, " p%d:%s", (is->leader + i) % n + 1, b);
        }
        put(k, "   Farbe: ");
        if (is->trick_suit == SUIT_NONE) put(k, "noch nicht festgelegt");
        else put(k, "%s", suit_name(is->trick_suit));
        if (is->trick_free) put(k, " (frei)");
        put(k, "\n");
    }

    bool any_void = false;
    for (int p = 0; p < n; p++) if (p != is->me && is->void_suits[p]) any_void = true;
    if (any_void) {
        put(k, "Bekannte Fehlfarben:");
        for (int p = 0; p < n; p++) {
            if (p == is->me || !is->void_suits[p]) continue;
            put(k, " p%d:", p + 1);
            const char *sep = " ";
            for (int s = 0; s < NUM_SUITS; s++)
                if ((is->void_suits[p] >> s) & 1) { put(k, "%s%s", sep, suit_name(s)); sep = "/"; }
        }
        put(k, "\n");
    }
    bool any_known = false;
    for (int p = 0; p < n; p++) if (is->known[p]) any_known = true;
    if (any_known) {
        put(k, "Sicher bekannte Karten:");
        for (int p = 0; p < n; p++) {
            if (!is->known[p]) continue;
            put(k, " p%d: ", p + 1);
            put_set(k, is->known[p]);
        }
        put(k, "\n");
    }
    if (is->given != CARD_NONE) {
        put(k, "Jongleur: gegeben ");
        put_card(k, is->given);
        put(k, " an p%d, erhalten ", (is->me + 1) % n + 1);
        put_card(k, is->received);
        put(k, " von p%d\n", (is->me + n - 1) % n + 1);
    }
    put(k, "Gespielt: ");
    put_set(k, is->played);
    put(k, "\nUnbekannte Karten: %d (Gegnerhände %d, Stapel %d)\n", cs_count(is->unknown),
        cs_count(is->unknown) - is->stack_size, is->stack_size);
    return sk.len;
}

void infostate_print(const InfoState *is, FILE *f) {
    char buf[4096];
    infostate_format(is, buf, sizeof buf);
    fputs(buf, f);
}
