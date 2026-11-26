#include "core/round.h"

#include <assert.h>
#include <string.h>

#define MASK_NUMBERS ((((CardSet)1) << NUM_NUMBER_CARDS) - 1)
#define MASK_WIZARDS (((CardSet)0xF) << CARD_WIZARD_FIRST)
#define MASK_JESTERS (((CardSet)0xF) << CARD_JESTER_FIRST)
#define SUIT_MASK(s) (((CardSet)0x1FFF) << (NUM_VALUES * (s)))

static const CardSet k_suit_mask[NUM_SUITS] = {SUIT_MASK(0), SUIT_MASK(1), SUIT_MASK(2), SUIT_MASK(3)};

/* --- Konfiguration ----------------------------------------------------------- */

RuleConfig rule_config_default(int players) {
    RuleConfig c;
    memset(&c, 0, sizeof c);
    c.players = (uint8_t)players;
    c.special_mask = SPECIAL_MASK_ALL;
    c.house_rule = true;
    c.cloud_suit_any = true;
    return c;
}

int rounds_for_players(int players) {
    return (players >= MIN_PLAYERS && players <= MAX_PLAYERS) ? 60 / players : 0;
}

CardSet rule_deck(const RuleConfig *cfg) {
    CardSet d = CARDSET_ALL;
    for (int c = CARD_DRAGON; c < NUM_CARDS; c++)
        if (!(cfg->special_mask & SPECIAL_BIT(c))) d = cs_remove(d, (Card)c);
    return d;
}

const char *setup_strerror(SetupStatus e) {
    switch (e) {
    case SETUP_OK: return "ok";
    case SETUP_ERR_NULL: return "NULL-Zeiger";
    case SETUP_ERR_PLAYERS: return "ungültige Spieleranzahl oder Sonderkarten-Maske";
    case SETUP_ERR_ROUND: return "ungültige Rundennummer";
    case SETUP_ERR_DEALER: return "ungültiger Geber";
    case SETUP_ERR_HANDS: return "Hände passen nicht (Größe, doppelte oder fremde Karten)";
    case SETUP_ERR_TRUMP: return "Trumpfkarte ungültig oder fehlt";
    case SETUP_ERR_NOTATION: return "Kurznotation nicht lesbar";
    }
    return "?";
}

const char *phase_name(int phase) {
    switch (phase) {
    case PHASE_TRUMP_CHOICE: return "TRUMP_CHOICE";
    case PHASE_WEREWOLF_CHOICE: return "WEREWOLF_CHOICE";
    case PHASE_BIDDING: return "BIDDING";
    case PHASE_PLAY: return "PLAY";
    case PHASE_JUGGLER_PASS: return "JUGGLER_PASS";
    case PHASE_CLOUD_ADJUST: return "CLOUD_ADJUST";
    case PHASE_ROUND_OVER: return "ROUND_OVER";
    }
    return "?";
}

/* --- Kartenklassen im Stich -------------------------------------------------- */

/* Wizard-artig für die Bedienpflicht (R-17): Wizard, Drache, Bombe, Gestaltwandler als Wizard. */
static inline bool is_wizardlike(Card c, uint8_t var) {
    return card_is_wizard(c) || c == CARD_DRAGON || c == CARD_BOMB ||
           (c == CARD_SHAPESHIFTER && var == GW_AS_WIZARD);
}
/* Narren-artig (R-17, R-24): Narr, Fee, Gestaltwandler als Narr. */
static inline bool is_jesterlike(Card c, uint8_t var) {
    return card_is_jester(c) || c == CARD_FAIRY || (c == CARD_SHAPESHIFTER && var == GW_AS_JESTER);
}
/* Farbe einer Farbkarte (R-13): Zahlenkarte oder Jongleur/Wolke; sonst SUIT_NONE. */
static inline int color_of(Card c, uint8_t var) {
    if (card_is_number(c)) return card_suit(c);
    if (c == CARD_JUGGLER || c == CARD_CLOUD) return var;
    return SUIT_NONE;
}
/* Rang einer Farbkarte, vierfach skaliert: Jongleur 7½ → 30, Wolke 9¾ → 38 (R-22). */
static inline int rank_of(Card c) {
    if (c == CARD_JUGGLER) return 7 * 4 + 2;
    if (c == CARD_CLOUD) return 9 * 4 + 2;
    return card_value(c) * 4;
}

/* Tatsächliches Exemplar auf der Hand für einen Vertreter (52 → kleinster Wizard, 56 → kleinster Narr). */
static inline Card resolve_copy(CardSet hand, Card c) {
    if (card_is_wizard(c)) return cs_first(hand & MASK_WIZARDS);
    if (card_is_jester(c)) return cs_first(hand & MASK_JESTERS);
    return cs_contains(hand, c) ? c : CARD_NONE;
}

/* --- Aufbau ------------------------------------------------------------------ */

static void start_bidding(RoundState *s) {
    s->phase = PHASE_BIDDING;
    s->bids_made = 0;
    s->current = (uint8_t)((s->dealer + 1) % s->cfg.players);
}

SetupStatus round_setup(RoundState *s, const RuleConfig *cfg, int round, int dealer,
                        const CardSet *hands, Card trump_card) {
    if (!s || !cfg || !hands) return SETUP_ERR_NULL;
    int n = cfg->players;
    if (n < MIN_PLAYERS || n > MAX_PLAYERS || (cfg->special_mask & ~SPECIAL_MASK_ALL))
        return SETUP_ERR_PLAYERS;
    if (round < 1 || round > rounds_for_players(n)) return SETUP_ERR_ROUND;
    if (dealer < 0 || dealer >= n) return SETUP_ERR_DEALER;

    CardSet deck = rule_deck(cfg), used = CARDSET_EMPTY;
    for (int p = 0; p < n; p++) {
        if ((hands[p] & ~deck) || (hands[p] & used) || cs_count(hands[p]) != round)
            return SETUP_ERR_HANDS;
        used |= hands[p];
    }
    if (trump_card != CARD_NONE && (!cs_contains(deck, trump_card) || cs_contains(used, trump_card)))
        return SETUP_ERR_TRUMP;
    CardSet rest = deck & ~used;
    if (trump_card == CARD_NONE && rest != CARDSET_EMPTY) return SETUP_ERR_TRUMP;

    memset(s, 0, sizeof *s);
    s->cfg = *cfg;
    for (int p = 0; p < n; p++) s->hands[p] = hands[p];
    s->stack = cs_remove(rest, trump_card);
    s->out = CARDSET_ALL & ~deck;
    s->round = (uint8_t)round;
    s->dealer = (uint8_t)dealer;
    s->leader = (uint8_t)((dealer + 1) % n);
    s->trump_card = trump_card;
    s->trump = SUIT_NONE;
    s->trick_suit = SUIT_NONE;
    s->werewolf_player = NO_PLAYER;
    memset(s->pass_pick, CARD_NONE, sizeof s->pass_pick);
    memset(s->trick_card, CARD_NONE, sizeof s->trick_card);

    /* R-09: Werwolf auf der Hand hat Vorrang vor der Trumpfbestimmung (O-03). */
    if (cs_contains(deck, CARD_WEREWOLF)) {
        for (int p = 0; p < n; p++) {
            if (!cs_contains(s->hands[p], CARD_WEREWOLF)) continue;
            if (trump_card == CARD_NONE) return SETUP_ERR_TRUMP; /* mit Standard-Maske nicht möglich */
            s->hands[p] = cs_add(cs_remove(s->hands[p], CARD_WEREWOLF), trump_card);
            s->out = cs_add(s->out, CARD_WEREWOLF);
            s->werewolf_player = (uint8_t)p;
            s->phase = PHASE_WEREWOLF_CHOICE;
            s->current = (uint8_t)p;
            return SETUP_OK;
        }
    }

    /* R-07: Trumpfbestimmung durch die aufgedeckte Karte. */
    switch (trump_card == CARD_NONE ? KIND_JESTER : card_kind(trump_card)) {
    case KIND_NUMBER:
        s->trump = (int8_t)card_suit(trump_card);
        start_bidding(s);
        break;
    case KIND_JESTER:
    case KIND_FAIRY:
    case KIND_BOMB:
        s->trump = SUIT_NONE;
        start_bidding(s);
        break;
    default: /* Wizard, Drache, Werwolf, Jongleur, Wolke, Gestaltwandler: Geber wählt (R-08) */
        s->phase = PHASE_TRUMP_CHOICE;
        s->current = (uint8_t)dealer;
        break;
    }
    return SETUP_OK;
}

SetupStatus round_init(RoundState *s, const RuleConfig *cfg, int round, int dealer, Rng *rng) {
    if (!s || !cfg || !rng) return SETUP_ERR_NULL;
    int n = cfg->players;
    if (n < MIN_PLAYERS || n > MAX_PLAYERS || (cfg->special_mask & ~SPECIAL_MASK_ALL))
        return SETUP_ERR_PLAYERS;
    if (round < 1 || round > rounds_for_players(n)) return SETUP_ERR_ROUND;

    uint8_t deck[NUM_CARDS];
    int m = 0;
    CardSet d = rule_deck(cfg);
    Card c;
    CS_FOREACH(c, d) deck[m++] = c;

    /* Teilmischen (Fisher-Yates): nur die Karten, die ausgeteilt bzw. aufgedeckt werden. */
    int need = n * round + 1;
    if (need > m) need = m;
    for (int i = 0; i < need; i++) {
        int j = i + (int)rng_below(rng, (uint64_t)(m - i));
        uint8_t t = deck[i];
        deck[i] = deck[j];
        deck[j] = t;
    }

    CardSet hands[MAX_PLAYERS] = {0};
    int k = 0;
    for (int p = 0; p < n; p++)
        for (int i = 0; i < round; i++) hands[p] |= cs_single(deck[k++]);
    Card trump = k < m ? deck[k] : CARD_NONE;
    return round_setup(s, cfg, round, dealer, hands, trump);
}

/* --- Legale Aktionen --------------------------------------------------------- */

static int legal_bids(const RoundState *s, Action *out) {
    int r = s->round, forbid = -1, k = 0;
    if (s->cfg.house_rule && s->bids_made == s->cfg.players - 1) { /* R-11 */
        int sum = 0;
        for (int p = 0; p < s->cfg.players; p++) sum += s->bids[p];
        int f = r - sum;
        if (f >= 0 && f <= r) forbid = f;
    }
    for (int b = 0; b <= r; b++)
        if (b != forbid) out[k++] = act_bid(b);
    return k;
}

static int legal_plays(const RoundState *s, Action *out) {
    CardSet h = s->hands[s->current];
    CardSet cand = cs_remove(h, CARD_WEREWOLF); /* der Werwolf wird nie ausgespielt (R-09) */
    bool must = s->trick_len > 0 && s->trick_suit != SUIT_NONE && !s->trick_free; /* R-14, R-17 */
    bool forced = false;
    if (must) {
        CardSet sm = k_suit_mask[s->trick_suit];
        if (h & sm) { /* Zahlenkarte der Stichfarbe auf der Hand: bedienen oder freie Karte (R-15) */
            cand = (h & sm) | (h & ~MASK_NUMBERS);
            cand = cs_remove(cand, CARD_WEREWOLF);
            forced = true;
        }
    }
    /* Gleichwertige Exemplare: nur der Vertreter. */
    CardSet w = cand & MASK_WIZARDS, j = cand & MASK_JESTERS;
    cand &= ~(w & (w - 1));
    cand &= ~(j & (j - 1));

    int k = 0;
    Card c;
    CS_FOREACH(c, cand) {
        if (c == CARD_JUGGLER || c == CARD_CLOUD) {
            for (int su = 0; su < NUM_SUITS; su++) {
                if (forced && !s->cfg.cloud_suit_any && su != s->trick_suit) continue; /* A-02 */
                out[k++] = act_play(c, su);
            }
        } else if (c == CARD_SHAPESHIFTER) {
            out[k++] = act_play(c, GW_AS_WIZARD);
            out[k++] = act_play(c, GW_AS_JESTER);
        } else if (card_is_wizard(c)) {
            out[k++] = act_play(CARD_WIZARD_FIRST, 0);
        } else if (card_is_jester(c)) {
            out[k++] = act_play(CARD_JESTER_FIRST, 0);
        } else {
            out[k++] = act_play(c, 0);
        }
    }
    return k;
}

static int legal_cloud(const RoundState *s, Action *out) {
    int b = s->bids[s->leader];
    bool up = b < s->round;  /* R-27: die Ansage bleibt im Bereich 0 … r */
    bool down = b > 0;
    if (s->cfg.cloud_keeps_house_rule && s->cfg.house_rule) {      /* A-04 (Gegenvariante) */
        int sum = 0;
        for (int p = 0; p < s->cfg.players; p++) sum += s->bids[p];
        bool up_ok = sum + 1 != s->round, down_ok = sum - 1 != s->round;
        if ((up && up_ok) || (down && down_ok)) { up = up && up_ok; down = down && down_ok; }
    }
    int k = 0;
    if (up) out[k++] = act_cloud(1);
    if (down) out[k++] = act_cloud(-1);
    return k;
}

int round_legal_actions(const RoundState *s, Action *out) {
    int k = 0;
    switch (s->phase) {
    case PHASE_TRUMP_CHOICE:
        for (int su = 0; su < NUM_SUITS; su++) out[k++] = act_trump(su);
        if (s->cfg.dealer_may_pick_no_trump) out[k++] = act_trump(TRUMP_ARG_NONE); /* A-01 */
        return k;
    case PHASE_WEREWOLF_CHOICE:
        for (int su = 0; su <= TRUMP_ARG_NONE; su++) out[k++] = act_trump(su);
        return k;
    case PHASE_BIDDING: return legal_bids(s, out);
    case PHASE_PLAY: return legal_plays(s, out);
    case PHASE_JUGGLER_PASS: {
        CardSet h = s->hands[s->current];
        CardSet w = h & MASK_WIZARDS, j = h & MASK_JESTERS;
        h &= ~(w & (w - 1));
        h &= ~(j & (j - 1));
        Card c;
        CS_FOREACH(c, h) {
            out[k++] = act_pass(card_is_wizard(c) ? CARD_WIZARD_FIRST
                                : card_is_jester(c) ? CARD_JESTER_FIRST : c);
        }
        return k;
    }
    case PHASE_CLOUD_ADJUST: return legal_cloud(s, out);
    default: return 0;
    }
}

bool round_is_legal(const RoundState *s, Action a) {
    if (s->phase == PHASE_ROUND_OVER) return false;
    if (a.type == ACT_PLAY || a.type == ACT_PASS) {
        if (resolve_copy(s->hands[s->current], a.card) == CARD_NONE) return false;
    }
    a = action_canonical(a);
    Action legal[MAX_LEGAL_ACTIONS];
    int n = round_legal_actions(s, legal);
    for (int i = 0; i < n; i++)
        if (action_equal(legal[i], a)) return true;
    return false;
}

/* --- Übergänge --------------------------------------------------------------- */

static void advance_after_trick(RoundState *s);

static void start_pass(RoundState *s) {
    s->phase = PHASE_JUGGLER_PASS;
    s->pass_count = 0;
    s->current = s->leader;
    memset(s->pass_pick, CARD_NONE, sizeof s->pass_pick);
}

static void start_cloud(RoundState *s) {
    s->phase = PHASE_CLOUD_ADJUST;
    s->current = s->leader; /* der Gewinner ist bereits der nächste Eröffner */
}

/* Entscheidet nach einem Stich, welcher Effekt (R-26, R-27) bzw. welche Phase als Nächstes kommt. */
static void advance_after_trick(RoundState *s) {
    bool jf = s->juggler_pending, cf = s->cloud_pending;
    if (jf && (!cf || !s->cfg.cloud_before_juggler)) { start_pass(s); return; }
    if (cf) { start_cloud(s); return; }
    if (s->tricks_played == s->round) {
        s->phase = PHASE_ROUND_OVER;
    } else {
        s->phase = PHASE_PLAY;
        s->current = s->leader;
    }
}

void round_trick_outcome(int players, int trump, int trick_suit, const Card *cards, const uint8_t *vars,
                         TrickOutcome *out) {
    int n = players;
    bool bomb = false, juggler = false, cloud = false;
    int dragon = -1, fairy = -1, wizard = -1, jester = -1;
    int best_trump = -1, best_trump_rank = -1, best_suit = -1, best_suit_rank = -1;

    for (int i = 0; i < n; i++) {
        Card c = cards[i];
        uint8_t var = vars[i];
        if (c == CARD_BOMB) bomb = true;
        if (c == CARD_JUGGLER) juggler = true;
        if (c == CARD_CLOUD) cloud = true;
        if (c == CARD_DRAGON) dragon = i;
        else if (c == CARD_FAIRY) fairy = i;
        if (wizard < 0 && (card_is_wizard(c) || (c == CARD_SHAPESHIFTER && var == GW_AS_WIZARD))) wizard = i;
        if (jester < 0 && is_jesterlike(c, var)) jester = i;
        int su = color_of(c, var);
        if (su != SUIT_NONE) {
            int rk = rank_of(c);
            if (su == trump && rk > best_trump_rank) { best_trump_rank = rk; best_trump = i; }
            if (su == trick_suit && rk > best_suit_rank) { best_suit_rank = rk; best_suit = i; }
        }
    }

    int w;
    if (dragon >= 0) w = fairy >= 0 ? fairy : dragon;   /* R-19, R-20 */
    else if (wizard >= 0) w = wizard;                   /* R-21 */
    else if (best_trump >= 0) w = best_trump;           /* R-22 */
    else if (best_suit >= 0) w = best_suit;             /* R-23 */
    else w = jester;                                    /* R-24 */
    assert(w >= 0);
    out->winner_pos = (uint8_t)w;
    out->bomb = bomb;
    out->juggler = juggler;
    out->cloud = cloud;
}

/* Wertet den vollen Stich aus (R-19 … R-25) und setzt Folgeeffekte. */
static void resolve_trick(RoundState *s, RoundEvent *ev) {
    int n = s->cfg.players;
    CardSet trick = CARDSET_EMPTY;
    for (int i = 0; i < n; i++) trick |= cs_single(s->trick_card[i]);
    TrickOutcome o;
    round_trick_outcome(n, s->trump, s->trick_suit, s->trick_card, s->trick_var, &o);
    bool bomb = o.bomb, juggler = o.juggler, cloud = o.cloud;
    int winner = (s->leader + o.winner_pos) % n;

    if (ev) {
        ev->trick_done = true;
        ev->trick_bombed = bomb;
        ev->trick_winner = (uint8_t)winner;
        ev->trick_leader = s->leader;
        memcpy(ev->trick_cards, s->trick_card, sizeof ev->trick_cards);
        memcpy(ev->trick_vars, s->trick_var, sizeof ev->trick_vars);
        ev->juggler_in_trick = juggler;
        ev->cloud_in_trick = cloud;
    }

    s->played |= trick;
    s->tricks_played++;
    if (bomb) s->bomb_tricks++;                         /* R-25 */
    else s->tricks_won[winner]++;
    s->leader = (uint8_t)winner;
    s->trick_len = 0;
    s->trick_suit = SUIT_NONE;
    s->trick_free = false;
    memset(s->trick_card, CARD_NONE, sizeof s->trick_card);
    s->juggler_pending = juggler && s->tricks_played < s->round; /* R-26: nicht im letzten Stich */
    s->cloud_pending = cloud && !bomb;                           /* R-27 */
    advance_after_trick(s);
}

void round_track_play(int8_t *trick_suit, bool *trick_free, const RuleConfig *cfg, int idx, Card c, uint8_t var) {
    int su = color_of(c, var);
    if (su != SUIT_NONE) {
        if (*trick_suit == SUIT_NONE) *trick_suit = (int8_t)su;                   /* R-13 */
    } else if (*trick_suit == SUIT_NONE && is_wizardlike(c, var)) {
        /* R-17/O-01: Wizard-artige Karte vor jeder Farbkarte macht den Stich frei.
         * A-05 (Gegenvariante): Bombe als Eröffnung bindet die Farbe wie ein Narr. */
        if (!(c == CARD_BOMB && idx == 0 && cfg->bomb_lead_binds_suit)) *trick_free = true;
    }
}

static void do_play(RoundState *s, Action a, RoundEvent *ev) {
    int n = s->cfg.players, p = s->current;
    Card c = resolve_copy(s->hands[p], a.card);
    assert(c != CARD_NONE);
    uint8_t var = (c == CARD_JUGGLER || c == CARD_CLOUD || c == CARD_SHAPESHIFTER) ? (uint8_t)a.arg : 0;
    s->hands[p] = cs_remove(s->hands[p], c);
    int idx = s->trick_len++;
    s->trick_card[idx] = c;
    s->trick_var[idx] = var;
    if (ev) ev->card = c;

    round_track_play(&s->trick_suit, &s->trick_free, &s->cfg, idx, c, var);

    if (s->trick_len == n) resolve_trick(s, ev);
    else s->current = (uint8_t)((p + 1) % n);
}

static void execute_pass(RoundState *s, RoundEvent *ev) {
    int n = s->cfg.players;
    for (int p = 0; p < n; p++) s->hands[p] = cs_remove(s->hands[p], s->pass_pick[p]);
    for (int p = 0; p < n; p++) s->hands[(p + 1) % n] = cs_add(s->hands[(p + 1) % n], s->pass_pick[p]);
    if (ev) {
        ev->pass_done = true;
        memcpy(ev->passed, s->pass_pick, sizeof ev->passed);
    }
    memset(s->pass_pick, CARD_NONE, sizeof s->pass_pick);
    s->juggler_pending = false;
    advance_after_trick(s);
}

void round_apply_ev(RoundState *s, Action a, RoundEvent *ev) {
    assert(round_is_legal(s, a));
    int n = s->cfg.players;
    if (ev) {
        memset(ev, 0, sizeof *ev);
        ev->action = a;
        ev->actor = s->current;
        ev->phase = s->phase;
        ev->card = CARD_NONE;
        ev->trick_winner = NO_PLAYER;
        memset(ev->trick_cards, CARD_NONE, sizeof ev->trick_cards);
        memset(ev->passed, CARD_NONE, sizeof ev->passed);
    }
    switch (s->phase) {
    case PHASE_TRUMP_CHOICE:
    case PHASE_WEREWOLF_CHOICE:
        s->trump = (a.arg == TRUMP_ARG_NONE) ? SUIT_NONE : a.arg;
        start_bidding(s);
        break;
    case PHASE_BIDDING:
        s->bids[s->current] = (int8_t)a.arg;
        if (++s->bids_made == n) {
            s->phase = PHASE_PLAY;
            s->current = s->leader;
        } else {
            s->current = (uint8_t)((s->current + 1) % n);
        }
        break;
    case PHASE_PLAY:
        do_play(s, a, ev);
        break;
    case PHASE_JUGGLER_PASS: {
        Card c = resolve_copy(s->hands[s->current], a.card);
        s->pass_pick[s->current] = c;
        if (ev) ev->card = c;
        if (++s->pass_count == n) execute_pass(s, ev);
        else s->current = (uint8_t)((s->current + 1) % n);
        break;
    }
    case PHASE_CLOUD_ADJUST:
        s->bids[s->leader] = (int8_t)(s->bids[s->leader] + a.arg);
        if (ev) ev->bid_after = s->bids[s->leader];
        s->cloud_pending = false;
        advance_after_trick(s);
        break;
    default:
        assert(!"round_apply in PHASE_ROUND_OVER");
    }
}

/* --- Wertung und Prüfung ----------------------------------------------------- */

void round_scores(const RoundState *s, int *out) {
    for (int p = 0; p < s->cfg.players; p++) {
        int bid = s->bids[p], won = s->tricks_won[p];
        out[p] = bid == won ? 20 + 10 * won : -10 * (bid > won ? bid - won : won - bid); /* R-28, R-29 */
    }
}

const char *round_validate(const RoundState *s) {
    int n = s->cfg.players, r = s->round;
    if (n < MIN_PLAYERS || n > MAX_PLAYERS) return "Spieleranzahl";
    if (r < 1 || r > rounds_for_players(n)) return "Rundennummer";
    if (s->phase > PHASE_ROUND_OVER) return "Phase";
    if (s->dealer >= n || s->leader >= n) return "Geber/Eröffner";
    if (s->phase != PHASE_ROUND_OVER && s->current >= n) return "aktueller Spieler";

    /* Jede Karte genau an einem Ort. */
    CardSet trick = CARDSET_EMPTY;
    for (int i = 0; i < s->trick_len; i++) {
        if (!card_is_valid(s->trick_card[i])) return "Stichkarte ungültig";
        trick |= cs_single(s->trick_card[i]);
    }
    if (s->trick_len >= n) return "Stich zu lang";
    if (cs_count(trick) != s->trick_len) return "Stichkarte doppelt";
    CardSet trump_pos = (card_is_valid(s->trump_card) && s->werewolf_player == NO_PLAYER)
                            ? cs_single(s->trump_card) : CARDSET_EMPTY;
    CardSet all = trick | s->stack | s->played | s->out | trump_pos;
    int total = cs_count(trick) + cs_count(s->stack) + cs_count(s->played) + cs_count(s->out) +
                cs_count(trump_pos);
    for (int p = 0; p < n; p++) {
        all |= s->hands[p];
        total += cs_count(s->hands[p]);
    }
    if (total != NUM_CARDS || all != CARDSET_ALL) return "Karten nicht genau einmal verteilt";

    /* Handgrößen. */
    for (int p = 0; p < n; p++) {
        int pos = (p - s->leader + n) % n;
        int expect = r - s->tricks_played - (pos < s->trick_len ? 1 : 0);
        if (cs_count(s->hands[p]) != expect) return "Handgröße";
    }
    if (s->tricks_played > r) return "zu viele Stiche";
    int won = 0;
    for (int p = 0; p < n; p++) won += s->tricks_won[p];
    if (won + s->bomb_tricks != s->tricks_played) return "Stiche + Bombenstiche != gespielte Stiche";
    if (cs_count(s->played) != s->tricks_played * n) return "gespielte Karten != Stiche * Spieler";
    if (s->trick_len > 0 && s->phase != PHASE_PLAY) return "Stich außerhalb von PLAY";
    if (s->phase == PHASE_PLAY && s->current != (s->leader + s->trick_len) % n) return "Spieler am Zug";
    if (s->phase == PHASE_BIDDING && s->current != (s->dealer + 1 + s->bids_made) % n) return "Ansager";
    if (s->phase == PHASE_ROUND_OVER && s->tricks_played != r) return "Runde nicht zu Ende gespielt";
    for (int p = 0; p < n; p++)
        if (s->bids[p] < 0 || s->bids[p] > r) return "Ansage außerhalb des Bereichs";

    /* Offene Entscheidung → es gibt mindestens eine legale Aktion. */
    if (s->phase != PHASE_ROUND_OVER) {
        Action legal[MAX_LEGAL_ACTIONS];
        if (round_legal_actions(s, legal) <= 0) return "keine legale Aktion";
    }
    return NULL;
}
