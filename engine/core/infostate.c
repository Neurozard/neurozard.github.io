#include "core/infostate.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* --- Hilfen ------------------------------------------------------------------ */

static bool fail(char *why, size_t cap, const char *fmt, ...) {
    if (why && cap) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(why, cap, fmt, ap);
        va_end(ap);
    }
    return false;
}

static int next_player(const InfoState *is, int p) { return (p + 1) % is->cfg.players; }
static int prev_player(const InfoState *is, int p) { return (p + is->cfg.players - 1) % is->cfg.players; }

static const char *cname(Card c) { return card_name(c); }

static CardSet known_all(const InfoState *is) {
    CardSet k = CARDSET_EMPTY;
    for (int p = 0; p < is->cfg.players; p++) k |= is->known[p];
    return k;
}

static CardSet trick_set(const InfoState *is) {
    CardSet t = CARDSET_EMPTY;
    for (int i = 0; i < is->trick_len; i++) t |= cs_single(is->trick_card[i]);
    return t;
}

static void recompute_unknown(InfoState *is) {
    CardSet deck = rule_deck(&is->cfg);
    CardSet trump_pos = (card_is_valid(is->trump_card) && is->werewolf_player == NO_PLAYER)
                            ? cs_single(is->trump_card) : CARDSET_EMPTY;
    is->unknown = deck & ~(is->hand | is->played | is->out | trick_set(is) | trump_pos | known_all(is));
}

int infostate_hand_size(const InfoState *is, int p) {
    int n = is->cfg.players;
    int pos = (p - is->leader + n) % n;
    return is->round - is->tricks_played - (pos < is->trick_len ? 1 : 0);
}

int infostate_unknown_count(const InfoState *is, int p) {
    return infostate_hand_size(is, p) - cs_count(is->known[p]);
}

bool infostate_possible(const InfoState *is, int p, Card c) {
    if (!card_is_valid(c) || p < 0 || p >= is->cfg.players) return false;
    if (p == is->me) return cs_contains(is->hand, c);
    if (cs_contains(is->known[p], c)) return true;
    if (!cs_contains(is->unknown, c)) return false;
    if (card_is_number(c) && (is->void_suits[p] >> card_suit(c)) & 1) return false;
    return true;
}

void infostate_shadow(const InfoState *is, RoundState *s, int as_player) {
    memset(s, 0, sizeof *s);
    s->cfg = is->cfg;
    s->round = is->round;
    s->dealer = is->dealer;
    s->phase = is->phase;
    s->current = (uint8_t)as_player;
    s->leader = is->leader;
    s->trick_len = is->trick_len;
    s->tricks_played = is->tricks_played;
    s->bomb_tricks = is->bomb_tricks;
    s->bids_made = is->bids_made;
    s->pass_count = is->pass_count;
    s->werewolf_player = is->werewolf_player;
    s->trump_card = is->trump_card;
    s->trump = is->trump;
    s->trick_suit = is->trick_suit;
    s->trick_free = is->trick_free;
    s->juggler_pending = is->juggler_pending;
    s->cloud_pending = is->cloud_pending;
    memcpy(s->bids, is->bids, sizeof s->bids);
    memcpy(s->tricks_won, is->tricks_won, sizeof s->tricks_won);
    memcpy(s->trick_card, is->trick_card, sizeof s->trick_card);
    memcpy(s->trick_var, is->trick_var, sizeof s->trick_var);
    s->played = is->played;
    s->out = is->out;
    memset(s->pass_pick, CARD_NONE, sizeof s->pass_pick);
    s->pass_pick[is->me] = is->pass_pick;
    s->hands[is->me] = is->hand;
}

void infostate_scores(const InfoState *is, int *out) {
    RoundState s;
    infostate_shadow(is, &s, is->me);
    round_scores(&s, out);
}

int infostate_legal_own_actions(const InfoState *is, Action *out) {
    if (is->phase == PHASE_ROUND_OVER || is->current != is->me) return 0;
    RoundState s;
    infostate_shadow(is, &s, is->me);
    return round_legal_actions(&s, out);
}

/* --- Aufbau ------------------------------------------------------------------ */

static void start_bidding(InfoState *is) {
    is->phase = PHASE_BIDDING;
    is->bids_made = 0;
    is->current = (uint8_t)next_player(is, is->dealer);
}

SetupStatus infostate_init(InfoState *is, const RuleConfig *cfg, int round, int dealer, int me, CardSet hand,
                           Card trump_card) {
    if (!is || !cfg) return SETUP_ERR_NULL;
    int n = cfg->players;
    if (n < MIN_PLAYERS || n > MAX_PLAYERS || (cfg->special_mask & ~SPECIAL_MASK_ALL)) return SETUP_ERR_PLAYERS;
    if (round < 1 || round > rounds_for_players(n)) return SETUP_ERR_ROUND;
    if (dealer < 0 || dealer >= n || me < 0 || me >= n) return SETUP_ERR_DEALER;
    CardSet deck = rule_deck(cfg);
    if ((hand & ~deck) || cs_count(hand) != round) return SETUP_ERR_HANDS;
    int rest = cs_count(deck) - n * round;
    if (trump_card == CARD_NONE) {
        if (rest != 0) return SETUP_ERR_TRUMP;
    } else {
        if (!cs_contains(deck, trump_card) || cs_contains(hand, trump_card) || rest < 1) return SETUP_ERR_TRUMP;
    }

    memset(is, 0, sizeof *is);
    is->cfg = *cfg;
    is->me = (uint8_t)me;
    is->round = (uint8_t)round;
    is->dealer = (uint8_t)dealer;
    is->leader = (uint8_t)((dealer + 1) % n);
    is->trump_card = trump_card;
    is->stack_size = (uint8_t)(rest - (trump_card == CARD_NONE ? 0 : 1));
    is->trump = SUIT_NONE;
    is->trick_suit = SUIT_NONE;
    is->werewolf_player = NO_PLAYER;
    is->out = CARDSET_ALL & ~deck;
    is->hand = hand;
    is->pass_pick = is->given = is->received = CARD_NONE;
    memset(is->trick_card, CARD_NONE, sizeof is->trick_card);

    /* R-09: Werwolf auf der eigenen Hand hat Vorrang vor der Trumpfbestimmung (O-03). */
    if (cs_contains(is->hand, CARD_WEREWOLF)) {
        if (trump_card == CARD_NONE) return SETUP_ERR_TRUMP;
        is->hand = cs_add(cs_remove(is->hand, CARD_WEREWOLF), trump_card);
        is->out = cs_add(is->out, CARD_WEREWOLF);
        is->werewolf_player = (uint8_t)me;
        is->phase = PHASE_WEREWOLF_CHOICE;
        is->current = (uint8_t)me;
        recompute_unknown(is);
        return SETUP_OK;
    }

    /* R-07: Trumpfbestimmung durch die aufgedeckte Karte. */
    switch (trump_card == CARD_NONE ? KIND_JESTER : card_kind(trump_card)) {
    case KIND_NUMBER:
        is->trump = (int8_t)card_suit(trump_card);
        start_bidding(is);
        break;
    case KIND_JESTER:
    case KIND_FAIRY:
    case KIND_BOMB:
        start_bidding(is);
        break;
    default:
        is->phase = PHASE_TRUMP_CHOICE;
        is->current = (uint8_t)dealer;
        break;
    }
    recompute_unknown(is);
    return SETUP_OK;
}

bool infostate_announce_werewolf(InfoState *is, int who) {
    int n = is->cfg.players;
    if (who < 0 || who >= n || who == is->me) return false;
    if (is->werewolf_player != NO_PLAYER) return false;
    if (is->phase > PHASE_BIDDING || is->bids_made != 0) return false;
    if (!(is->cfg.special_mask & SPECIAL_BIT(CARD_WEREWOLF))) return false;
    if (!card_is_valid(is->trump_card) || is->trump_card == CARD_WEREWOLF) return false;
    if (cs_contains(is->hand, CARD_WEREWOLF)) return false;
    is->werewolf_player = (uint8_t)who;
    is->known[who] = cs_add(is->known[who], is->trump_card);
    is->out = cs_add(is->out, CARD_WEREWOLF);
    is->trump = SUIT_NONE;
    is->phase = PHASE_WEREWOLF_CHOICE;
    is->current = (uint8_t)who;
    recompute_unknown(is);
    return true;
}

bool infostate_from_round(InfoState *is, const RoundState *s, int me) {
    if (!is || !s || me < 0 || me >= s->cfg.players) return false;
    if (s->tricks_played != 0 || s->trick_len != 0 || s->bids_made != 0 || s->phase > PHASE_BIDDING) return false;
    CardSet hand = s->hands[me];
    if (s->werewolf_player == me) {
        if (!card_is_valid(s->trump_card) || !cs_contains(hand, s->trump_card)) return false;
        hand = cs_add(cs_remove(hand, s->trump_card), CARD_WEREWOLF); /* Zustand vor dem Tausch */
    }
    if (infostate_init(is, &s->cfg, s->round, s->dealer, me, hand, s->trump_card) != SETUP_OK) return false;
    if (s->werewolf_player != NO_PLAYER && s->werewolf_player != me)
        return infostate_announce_werewolf(is, s->werewolf_player);
    return true;
}

/* --- Ereignisse: Sicht ------------------------------------------------------- */

void event_view_for(const RoundEvent *ev, int me, RoundEvent *out) {
    *out = *ev;
    if (ev->phase == PHASE_JUGGLER_PASS && ev->action.type == ACT_PASS && ev->actor != me) {
        out->card = CARD_UNKNOWN;
        out->action.card = CARD_UNKNOWN;
    }
    if (ev->pass_done) {
        int n = 0;
        for (int p = 0; p < MAX_PLAYERS; p++)
            if (ev->passed[p] != CARD_NONE) n = p + 1;
        for (int p = 0; p < n; p++) {
            bool mine = p == me, to_me = n > 0 && (p + 1) % n == me;
            if (!mine && !to_me) out->passed[p] = CARD_UNKNOWN;
        }
    }
}

/* --- Ereignisse: Prüfung ----------------------------------------------------- */

/* Begründung, warum eine öffentliche Entscheidung (Ansage, Trumpf, Wolke) nicht erlaubt ist. */
static bool reject_public(const InfoState *is, Action a, char *why, size_t cap) {
    RoundState s;
    infostate_shadow(is, &s, is->current);
    if (round_is_legal(&s, a)) return true;
    int p = is->current + 1;
    switch (is->phase) {
    case PHASE_BIDDING:
        if (a.arg < 0 || a.arg > is->round) return fail(why, cap, "Die Ansage muss zwischen 0 und %d liegen.", is->round);
        return fail(why, cap, "Hausregel: p%d darf nicht %d ansagen (die Summe wäre %d).", p, a.arg, is->round);
    case PHASE_TRUMP_CHOICE:
        return fail(why, cap, "Der Geber muss eine Farbe wählen (nicht „kein Trumpf“).");
    case PHASE_CLOUD_ADJUST:
        if (is->cfg.cloud_keeps_house_rule && is->cfg.house_rule && (a.arg == 1 || a.arg == -1)) {
            int b = is->bids[is->leader] + a.arg;
            if (b >= 0 && b <= is->round)
                return fail(why, cap, "Hausregel: die Summe der Ansagen darf nicht %d sein.", is->round);
        }
        return fail(why, cap, "p%d muss seine Ansage um ±1 ändern und im Bereich 0 bis %d bleiben (jetzt %d).", p,
                    is->round, is->bids[is->leader]);
    default:
        return fail(why, cap, "Diese Entscheidung ist jetzt nicht erlaubt.");
    }
}

static bool trick_binds(const InfoState *is) {
    return is->trick_len > 0 && is->trick_suit != SUIT_NONE && !is->trick_free;
}

static bool check_play(const InfoState *is, const RoundEvent *ev, char *why, size_t cap) {
    int n = is->cfg.players, me = is->me, actor = ev->actor;
    Card c = ev->card;
    Action a = ev->action;
    if (a.type != ACT_PLAY) return fail(why, cap, "Jetzt wird eine Karte ausgespielt.");
    if (!card_is_valid(c)) return fail(why, cap, "ungültige Karte");
    if (c == CARD_WEREWOLF) return fail(why, cap, "Der Werwolf wird nie ausgespielt.");
    if (!cs_contains(rule_deck(&is->cfg), c))
        return fail(why, cap, "%s ist nicht im Spiel.", cname(c));
    if (action_to_index(a) < 0) return fail(why, cap, "ungültige Aktion");
    Action ca = action_canonical(a);
    if (!action_equal(ca, action_canonical(act_play(c, a.arg))))
        return fail(why, cap, "Karte und Aktion passen nicht zusammen.");
    if (cs_contains(is->played, c)) return fail(why, cap, "%s ist schon gespielt.", cname(c));
    if (cs_contains(trick_set(is), c)) return fail(why, cap, "%s liegt schon im Stich.", cname(c));

    if (actor == me) {
        if (!cs_contains(is->hand, c)) return fail(why, cap, "%s liegt nicht auf deiner Hand.", cname(c));
        RoundState s;
        infostate_shadow(is, &s, me);
        if (round_is_legal(&s, a)) return true;
        if (trick_binds(is) && card_is_number(c) && card_suit(c) != is->trick_suit)
            return fail(why, cap, "Du musst %s bedienen.", suit_name(is->trick_suit));
        if (trick_binds(is) && (c == CARD_JUGGLER || c == CARD_CLOUD))
            return fail(why, cap, "Du musst als Farbe %s ansagen.", suit_name(is->trick_suit));
        return fail(why, cap, "Dieser Zug ist nicht erlaubt.");
    }

    if (cs_contains(is->hand, c)) return fail(why, cap, "%s liegt auf deiner Hand.", cname(c));
    if (c == is->trump_card && is->werewolf_player == NO_PLAYER)
        return fail(why, cap, "%s ist die offene Trumpfkarte.", cname(c));
    for (int q = 0; q < n; q++)
        if (q != actor && q != me && cs_contains(is->known[q], c))
            return fail(why, cap, "%s liegt sicher bei p%d.", cname(c), q + 1);
    if (card_is_number(c) && ((is->void_suits[actor] >> card_suit(c)) & 1))
        return fail(why, cap, "p%d hat kein %s (steht fest).", actor + 1, suit_name(card_suit(c)));
    if (!infostate_possible(is, actor, c)) return fail(why, cap, "%s kann p%d nicht halten.", cname(c), actor + 1);
    if (trick_binds(is)) {
        CardSet sure = is->known[actor] & cs_suit_mask(is->trick_suit);
        bool wrong_number = card_is_number(c) && card_suit(c) != is->trick_suit;
        bool wrong_cloud = (c == CARD_JUGGLER || c == CARD_CLOUD) && !is->cfg.cloud_suit_any && a.arg != is->trick_suit;
        if (sure && (wrong_number || wrong_cloud))
            return fail(why, cap, "p%d muss %s bedienen (er hält %s).", actor + 1, suit_name(is->trick_suit),
                        cname(cs_first(sure)));
    }
    return true;
}

static bool check_pass(const InfoState *is, const RoundEvent *ev, char *why, size_t cap) {
    int n = is->cfg.players, me = is->me;
    if (ev->action.type != ACT_PASS) return fail(why, cap, "Jetzt wird eine Karte weitergegeben.");
    Card mine = CARD_NONE;
    if (ev->actor == me) {
        if (!card_is_valid(ev->card) || !cs_contains(is->hand, ev->card))
            return fail(why, cap, "Die weitergegebene Karte liegt nicht auf deiner Hand.");
        mine = ev->card;
    } else {
        if (ev->card != CARD_UNKNOWN) return fail(why, cap, "Fremde Weitergaben sind verdeckt.");
        mine = is->pass_pick;
    }
    bool last = is->pass_count + 1 == n;
    if (ev->pass_done != last) return fail(why, cap, "Der Tausch geschieht erst nach der letzten Weitergabe.");
    if (last) {
        if (mine == CARD_NONE || ev->passed[me] != mine) return fail(why, cap, "Eigene Weitergabe fehlt oder stimmt nicht.");
        Card r = ev->passed[prev_player(is, me)];
        if (!card_is_valid(r)) return fail(why, cap, "Die erhaltene Karte muss bekannt sein.");
        if (cs_contains(is->hand, r)) return fail(why, cap, "%s liegt auf deiner Hand.", cname(r));
        if (!infostate_possible(is, prev_player(is, me), r))
            return fail(why, cap, "%s kann p%d nicht weitergegeben haben.", cname(r), prev_player(is, me) + 1);
    }
    return true;
}

bool infostate_check_event(const InfoState *is, const RoundEvent *ev, char *why, size_t why_cap) {
    if (why && why_cap) why[0] = 0;
    if (!is || !ev) return fail(why, why_cap, "interner Fehler");
    int n = is->cfg.players;
    if (is->phase == PHASE_ROUND_OVER) return fail(why, why_cap, "Die Runde ist schon beendet.");
    if (ev->phase != is->phase) return fail(why, why_cap, "Das passt nicht zur aktuellen Phase.");
    if (ev->actor >= n) return fail(why, why_cap, "ungültiger Spieler");
    if (ev->actor != is->current)
        return fail(why, why_cap, "p%d ist nicht an der Reihe (am Zug: p%d).", ev->actor + 1, is->current + 1);
    Action a = ev->action;
    switch (is->phase) {
    case PHASE_TRUMP_CHOICE:
    case PHASE_WEREWOLF_CHOICE:
        if (a.type != ACT_TRUMP) return fail(why, why_cap, "Jetzt wird der Trumpf gewählt.");
        return reject_public(is, a, why, why_cap);
    case PHASE_BIDDING:
        if (a.type != ACT_BID) return fail(why, why_cap, "Jetzt wird angesagt.");
        return reject_public(is, a, why, why_cap);
    case PHASE_CLOUD_ADJUST:
        if (a.type != ACT_CLOUD) return fail(why, why_cap, "Jetzt ändert der Wolke-Gewinner seine Ansage.");
        return reject_public(is, a, why, why_cap);
    case PHASE_PLAY: return check_play(is, ev, why, why_cap);
    case PHASE_JUGGLER_PASS: return check_pass(is, ev, why, why_cap);
    default: return fail(why, why_cap, "Die Runde ist schon beendet.");
    }
}

/* --- Ereignisse: Anwenden ---------------------------------------------------- */

static void advance_after_trick(InfoState *is) {
    bool jf = is->juggler_pending, cf = is->cloud_pending;
    if (jf && (!cf || !is->cfg.cloud_before_juggler)) {
        is->phase = PHASE_JUGGLER_PASS;
        is->pass_count = 0;
        is->current = is->leader;
        is->pass_pick = CARD_NONE;
        return;
    }
    if (cf) {
        is->phase = PHASE_CLOUD_ADJUST;
        is->current = is->leader;
        return;
    }
    if (is->tricks_played == is->round) {
        is->phase = PHASE_ROUND_OVER;
    } else {
        is->phase = PHASE_PLAY;
        is->current = is->leader;
    }
}

static void finish_trick(InfoState *is) {
    int n = is->cfg.players;
    TrickOutcome o;
    round_trick_outcome(n, is->trump, is->trick_suit, is->trick_card, is->trick_var, &o);
    int winner = (is->leader + o.winner_pos) % n;
    assert(is->tricks_played < MAX_ROUND_CARDS);
    TrickRecord *t = &is->tricks[is->tricks_played];
    memset(t, 0, sizeof *t);
    memset(t->cards, CARD_NONE, sizeof t->cards);
    memcpy(t->cards, is->trick_card, (size_t)n * sizeof t->cards[0]);
    memcpy(t->vars, is->trick_var, (size_t)n * sizeof t->vars[0]);
    t->leader = is->leader;
    t->winner = (uint8_t)winner;
    t->bombed = o.bomb;

    is->played |= trick_set(is);
    is->tricks_played++;
    if (o.bomb) is->bomb_tricks++;
    else is->tricks_won[winner]++;
    is->leader = (uint8_t)winner;
    is->trick_len = 0;
    is->trick_suit = SUIT_NONE;
    is->trick_free = false;
    memset(is->trick_card, CARD_NONE, sizeof is->trick_card);
    memset(is->trick_var, 0, sizeof is->trick_var);
    is->juggler_pending = o.juggler && is->tricks_played < is->round;
    is->cloud_pending = o.cloud && !o.bomb;
    advance_after_trick(is);
}

static void apply_play(InfoState *is, const RoundEvent *ev) {
    int n = is->cfg.players, actor = ev->actor;
    Card c = ev->card;
    uint8_t var = (c == CARD_JUGGLER || c == CARD_CLOUD || c == CARD_SHAPESHIFTER) ? (uint8_t)ev->action.arg : 0;
    if (actor != is->me && trick_binds(is)) {
        /* Fehlfarbe: Zahlenkarte einer anderen Farbe trotz Bedienpflicht (freie Karten dürfen immer). */
        bool wrong_number = card_is_number(c) && card_suit(c) != is->trick_suit;
        bool wrong_cloud = (c == CARD_JUGGLER || c == CARD_CLOUD) && !is->cfg.cloud_suit_any && var != is->trick_suit;
        if (wrong_number || wrong_cloud) is->void_suits[actor] |= (uint8_t)(1u << is->trick_suit);
    }
    int idx = is->trick_len++;
    round_track_play(&is->trick_suit, &is->trick_free, &is->cfg, idx, c, var);
    is->trick_card[idx] = c;
    is->trick_var[idx] = var;
    if (actor == is->me) is->hand = cs_remove(is->hand, c);
    else is->known[actor] = cs_remove(is->known[actor], c);
    if (is->trick_len == n) finish_trick(is);
    else is->current = (uint8_t)next_player(is, actor);
}

static void apply_pass(InfoState *is, const RoundEvent *ev) {
    int n = is->cfg.players, me = is->me;
    if (ev->actor == me) is->pass_pick = ev->card;
    is->pass_count++;
    if (!ev->pass_done) {
        is->current = (uint8_t)next_player(is, ev->actor);
        return;
    }
    int prev = prev_player(is, me), next = next_player(is, me);
    Card given = is->pass_pick, received = ev->passed[prev];
    is->given = given;
    is->received = received;
    is->hand = cs_add(cs_remove(is->hand, given), received);
    /* Wissen über Gegner: Wer unbekannt weitergibt, kann auch Bekanntes abgeben – ausgenommen mein rechter
     * Nachbar: seine einzige abgegebene Karte ist `received`, alles andere Bekannte behält er. */
    uint8_t void_before[MAX_PLAYERS];
    memcpy(void_before, is->void_suits, sizeof void_before);
    for (int q = 0; q < n; q++) {
        if (q == me) continue;
        if (q == prev) is->known[q] = cs_remove(is->known[q], received);
        else is->known[q] = CARDSET_EMPTY;
        /* Fehlfarben: Wer die Karte nicht von mir bekam, bekam eine unbekannte Karte seines rechten
         * Nachbarn – hatte der die Farbe auch nicht, kann sie nicht dabei gewesen sein, und die Fehlfarbe bleibt
         * (die abgegebene Karte war ohnehin keine dieser Farbe). Mein linker Nachbar bekam sicher `given`: er
         * behält jede Fehlfarbe außer der von `given`. */
        if (q == next) {
            if (card_is_number(given)) is->void_suits[q] &= (uint8_t)~(1u << card_suit(given));
        } else {
            is->void_suits[q] &= void_before[prev_player(is, q)];
        }
    }
    is->known[next] = cs_add(is->known[next], given);
    is->pass_pick = CARD_NONE;
    is->juggler_pending = false;
    advance_after_trick(is);
}

bool infostate_observe(InfoState *is, const RoundEvent *ev) {
    if (!infostate_check_event(is, ev, NULL, 0)) return false;
    int n = is->cfg.players;
    switch (is->phase) {
    case PHASE_TRUMP_CHOICE:
    case PHASE_WEREWOLF_CHOICE:
        is->trump = (ev->action.arg == TRUMP_ARG_NONE) ? SUIT_NONE : ev->action.arg;
        start_bidding(is);
        break;
    case PHASE_BIDDING:
        is->bids[ev->actor] = ev->action.arg;
        if (++is->bids_made == n) {
            is->phase = PHASE_PLAY;
            is->current = is->leader;
        } else {
            is->current = (uint8_t)next_player(is, ev->actor);
        }
        break;
    case PHASE_PLAY: apply_play(is, ev); break;
    case PHASE_JUGGLER_PASS: apply_pass(is, ev); break;
    case PHASE_CLOUD_ADJUST:
        is->bids[is->leader] = (int8_t)(is->bids[is->leader] + ev->action.arg);
        is->cloud_pending = false;
        advance_after_trick(is);
        break;
    default: return false;
    }
    recompute_unknown(is);
    return true;
}

/* --- Prüfung gegen die Wahrheit ---------------------------------------------- */

bool infostate_consistent_with(const InfoState *is, const RoundState *t) {
    int n = is->cfg.players, me = is->me;
    if (t->cfg.players != n || me >= n) return false;
    if (is->round != t->round || is->dealer != t->dealer || is->phase != t->phase) return false;
    if (t->phase != PHASE_ROUND_OVER && is->current != t->current) return false;
    if (is->leader != t->leader || is->trick_len != t->trick_len || is->tricks_played != t->tricks_played ||
        is->bomb_tricks != t->bomb_tricks || is->bids_made != t->bids_made)
        return false;
    if (t->phase == PHASE_JUGGLER_PASS && is->pass_count != t->pass_count) return false;
    if (is->werewolf_player != t->werewolf_player || is->trump_card != t->trump_card || is->trump != t->trump ||
        is->trick_suit != t->trick_suit || is->trick_free != t->trick_free ||
        is->juggler_pending != t->juggler_pending || is->cloud_pending != t->cloud_pending)
        return false;
    if (memcmp(is->bids, t->bids, sizeof is->bids) != 0 || memcmp(is->tricks_won, t->tricks_won, sizeof is->tricks_won) != 0)
        return false;
    for (int i = 0; i < t->trick_len; i++)
        if (is->trick_card[i] != t->trick_card[i] || is->trick_var[i] != t->trick_var[i]) return false;
    if (is->played != t->played || is->out != t->out) return false;
    if (is->hand != t->hands[me]) return false;
    if (is->pass_pick != t->pass_pick[me]) return false;
    if (is->known[me] != 0 || is->void_suits[me] != 0) return false;

    CardSet opp = t->stack, kn = CARDSET_EMPTY;
    int stack_n = cs_count(t->stack);
    if (stack_n != is->stack_size) return false;
    for (int p = 0; p < n; p++) {
        if (p == me) continue;
        if (cs_count(t->hands[p]) != infostate_hand_size(is, p)) return false;
        if (is->known[p] & ~t->hands[p]) return false;
        for (int s = 0; s < NUM_SUITS; s++)
            if (((is->void_suits[p] >> s) & 1) && (t->hands[p] & cs_suit_mask(s))) return false;
        opp |= t->hands[p];
        kn |= is->known[p];
    }
    if (is->unknown != (opp & ~kn)) return false;
    return true;
}
