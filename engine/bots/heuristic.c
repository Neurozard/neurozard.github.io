#include "bots/heuristic.h"

#include <assert.h>
#include <math.h>
#include <string.h>

static const HeuParams DEFAULT_PARAMS = {
    .p_fool = 0.02,
    .p_fairy = 0.03,
    .p_bomb = 0.0,
    .p_shapeshifter = 0.50,
    .p_juggler = 0.45,
    .p_cloud = 0.40,
    .q_scale = 3.0,
    .need_play = 0.80,
    .noneed_play = 0.20,
    .bomb_weight = 0.30,
    .max_play = 0.95,
    .win_thr = 0.45,
    .lose_thr = 0.15,
    .bid_shift = -0.15,
    .pass_surplus = 0.0,
};

HeuParams heuristic_params_default(void) { return DEFAULT_PARAMS; }
const HeuParams *heuristic_params_ref(void) { return &DEFAULT_PARAMS; }

#define WIZ_MASK ((((CardSet)1 << NUM_WIZARDS) - 1) << CARD_WIZARD_FIRST)
#define NUM_MASK ((((CardSet)1) << NUM_NUMBER_CARDS) - 1)
#define BIT(c) (((CardSet)1) << (c))

/* Rechenkontext einer Entscheidung: alles, was aus dem InfoState abgeleitet wird. */
typedef struct {
    const InfoState *is;
    const HeuParams *P;
    int n, me, tl;                    /* Spieler, ich, Karten auf meiner Hand */
    CardSet unseen;                   /* Karten, die ich nicht sehe: Gegnerhände + Stapel */
    CardSet pool[MAX_PLAYERS];        /* unbekannte Karten, die Spieler j halten kann (ohne Fehlfarben) */
    CardSet known[MAX_PLAYERS];
    double Lb[MAX_PLAYERS], Kb[MAX_PLAYERS];  /* Ansage-Modus: ln(1 − h·q) für unbekannte, ln(1 − q) für bekannte */
    double Lp[MAX_PLAYERS], Kp[MAX_PLAYERS];  /* Spiel-Modus: wie oben mit der Bedarfs-Spielchance */
    double pv[MAX_PLAYERS][NUM_SUITS];        /* Chance, dass j keine Zahlenkarte der Farbe hat; −1 = noch nicht berechnet */
    int ucnt[MAX_PLAYERS];
    double pot[NUM_CARDS];                    /* Zwischenspeicher: Stichchance je Karte, −1 = noch nicht berechnet */
} Hc;

static double clamp(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }

static void hc_init(Hc *c, const InfoState *is, const HeuParams *P) {
    memset(c, 0, sizeof *c);
    c->is = is;
    c->P = P;
    c->n = is->cfg.players;
    c->me = is->me;
    c->tl = cs_count(is->hand);
    c->unseen = is->unknown;
    int r_eff = c->tl > 0 ? c->tl : 1;
    double qb = clamp(P->q_scale / r_eff, 0.0, P->max_play);
    bool playing = is->phase >= PHASE_PLAY;
    for (int j = 0; j < c->n; j++) {
        for (int s = 0; s < NUM_SUITS; s++) c->pv[j][s] = -1;
        if (j == c->me) continue;
        c->known[j] = is->known[j];
        c->unseen |= is->known[j];
        CardSet voidmask = 0;
        for (int s = 0; s < NUM_SUITS; s++)
            if ((is->void_suits[j] >> s) & 1) voidmask |= cs_suit_mask(s);
        c->pool[j] = is->unknown & ~voidmask;
        int ucnt = infostate_hand_size(is, j) - cs_count(is->known[j]);
        if (ucnt < 0) ucnt = 0;
        c->ucnt[j] = ucnt;
        int sz = cs_count(c->pool[j]);
        double h = sz > 0 ? clamp((double)ucnt / sz, 0.0, 1.0) : 0.0;
        c->Lb[j] = log(1.0 - h * qb);
        c->Kb[j] = log(1.0 - qb);
        double qp = P->need_play;
        if (playing) qp = (is->bids[j] - (int)is->tricks_won[j] > 0) ? P->need_play : P->noneed_play;
        qp = clamp(qp, 0.0, P->max_play);
        c->Lp[j] = log(1.0 - h * qp);
        c->Kp[j] = log(1.0 - qp);
    }
    for (int i = 0; i < NUM_CARDS; i++) c->pot[i] = -1;
}

/* Chance, dass j keine Zahlenkarte der Farbe s hält (dann darf er stechen). */
static double pvoid(Hc *c, int j, int s) {
    double *v = &c->pv[j][s];
    if (*v >= 0) return *v;
    if ((c->is->void_suits[j] >> s) & 1) return *v = 1.0;
    if (c->known[j] & cs_suit_mask(s)) return *v = 0.0;
    int ns = cs_count(c->pool[j] & cs_suit_mask(s)), sz = cs_count(c->pool[j]);
    if (sz == 0 || c->ucnt[j] == 0) return *v = 1.0;
    return *v = pow(clamp(1.0 - (double)ns / sz, 0.0, 1.0), c->ucnt[j]);
}

/* Stärkere Karten, die dem Spieler noch gefährlich werden können. */
typedef struct {
    CardSet plain;  /* immer spielbar: Wizard, Drache, Gestaltwandler, Jongleur/Wolke, höhere Karte der Stichfarbe */
    CardSet trump;  /* sticht nur, wenn der Spieler die Stichfarbe nicht bedienen kann */
    bool bomb;
    int s_top;      /* Stichfarbe für die Fehlfarben-Chance, −1 = keine Einschränkung */
} BeatSet;

static double jc_value(Card c) { return c == CARD_JUGGLER ? 7.5 : 9.75; }

static void beat_set(const Hc *c, Card top, uint8_t var, BeatSet *B) {
    CardSet U = c->unseen;
    int T = c->is->trump;
    memset(B, 0, sizeof *B);
    B->s_top = -1;
    B->bomb = cs_contains(U, CARD_BOMB);
    CardKind k = card_kind(top);
    if (k == KIND_SHAPESHIFTER) k = var == GW_AS_WIZARD ? KIND_WIZARD : KIND_JESTER;
    switch (k) {
    case KIND_DRAGON: B->plain = U & BIT(CARD_FAIRY); break;
    case KIND_WIZARD: B->plain = U & BIT(CARD_DRAGON); break;
    case KIND_JESTER:
    case KIND_FAIRY:
        B->plain = U & (WIZ_MASK | BIT(CARD_DRAGON) | BIT(CARD_SHAPESHIFTER) | BIT(CARD_JUGGLER) | BIT(CARD_CLOUD) |
                        NUM_MASK);
        if (k == KIND_FAIRY) B->plain &= ~BIT(CARD_DRAGON); /* der Drache im Stich hilft der Fee (R-19) */
        break;
    default: { /* Zahlenkarte, Jongleur, Wolke: Farbkarte mit Wert */
        int s = card_is_number(top) ? card_suit(top) : var;
        double v = card_is_number(top) ? card_value(top) : jc_value(top);
        B->plain = U & (WIZ_MASK | BIT(CARD_DRAGON) | BIT(CARD_SHAPESHIFTER));
        CardSet higher = 0;
        for (int w = (int)v + 1; w <= NUM_VALUES; w++) higher |= BIT(card_make(s, w));
        B->plain |= U & higher;
        bool trump_top = s == T;
        for (Card jc = CARD_JUGGLER; jc <= CARD_CLOUD; jc++)
            if (cs_contains(U, jc) && jc != top && ((T >= 0 && !trump_top) || v < jc_value(jc))) B->plain |= BIT(jc);
        if (T >= 0 && !trump_top) {
            B->trump = U & cs_suit_mask(T);
            B->s_top = s;
        }
        break;
    }
    }
}

/* ln der Chance, dass kein Spieler aus `later` (Bitmaske der Plätze) den Stich noch überbietet. */
static double log_not_beaten(Hc *c, const BeatSet *B, unsigned later, bool bid_mode, bool free_trick) {
    double lp = 0;
    double bw = c->P->bomb_weight;
    for (int j = 0; j < c->n; j++) {
        if (!((later >> j) & 1)) continue;
        double Lu = bid_mode ? c->Lb[j] : c->Lp[j], Lk = bid_mode ? c->Kb[j] : c->Kp[j];
        double nu = cs_count(B->plain & c->pool[j]), nk = cs_count(B->plain & c->known[j]);
        if (B->bomb) {
            if (cs_contains(c->pool[j], CARD_BOMB)) nu += bw;
            if (cs_contains(c->known[j], CARD_BOMB)) nk += bw;
        }
        double tu = cs_count(B->trump & c->pool[j]), tk = cs_count(B->trump & c->known[j]);
        double pv = (B->s_top >= 0 && !free_trick) ? pvoid(c, j, B->s_top) : 1.0;
        lp += (nu + tu * pv) * Lu + (nk + tk * pv) * Lk;
    }
    return lp;
}

/* Chance, dass `mine` (mit Variante) den Stich gewinnt, wenn der Stich schon `tc[0..len-1]` enthält.
 * bid_mode: Eröffnung ohne Stichkontext (len = 0), alle Gegner folgen noch. */
static double win_prob(Hc *c, const Card *tc, const uint8_t *tv, int len, Card mine, uint8_t var, bool bid_mode) {
    const InfoState *is = c->is;
    int n = c->n;
    if (mine == CARD_BOMB) return 0.0;
    Card cards[MAX_PLAYERS];
    uint8_t vars[MAX_PLAYERS];
    for (int i = 0; i < len; i++) {
        if (tc[i] == CARD_BOMB) return 0.0;
        cards[i] = tc[i];
        vars[i] = tv[i];
    }
    cards[len] = mine;
    vars[len] = var;
    int8_t ts = SUIT_NONE;
    bool fr = false;
    for (int i = 0; i <= len; i++) round_track_play(&ts, &fr, &is->cfg, i, cards[i], vars[i]);
    TrickOutcome o;
    round_trick_outcome(len + 1, is->trump, ts, cards, vars, &o);
    if (o.winner_pos != len) return 0.0;
    unsigned later = 0;
    if (bid_mode) {
        for (int j = 0; j < n; j++)
            if (j != c->me) later |= 1u << j;
    } else {
        for (int i = len + 1; i < n; i++) later |= 1u << ((is->leader + i) % n);
    }
    if (later == 0) return 1.0;
    BeatSet B;
    beat_set(c, mine, var, &B);
    return exp(log_not_beaten(c, &B, later, bid_mode, fr));
}

/* Mittlere Stichchance einer Karte auf der Hand (Ansage, Kostenrang). */
static double card_pot(Hc *c, Card card) {
    double *v = &c->pot[card];
    if (*v >= 0) return *v;
    const HeuParams *P = c->P;
    switch (card_kind(card)) {
    case KIND_NUMBER:
    case KIND_WIZARD:
    case KIND_DRAGON: *v = win_prob(c, NULL, NULL, 0, card, 0, true); break;
    case KIND_JESTER: *v = P->p_fool; break;
    case KIND_FAIRY: *v = cs_contains(c->unseen, CARD_DRAGON) ? P->p_fairy : 0.0; break;
    case KIND_BOMB: *v = P->p_bomb; break;
    case KIND_JUGGLER: *v = P->p_juggler; break;
    case KIND_CLOUD: *v = P->p_cloud; break;
    case KIND_SHAPESHIFTER: *v = P->p_shapeshifter; break;
    default: *v = 0.3; break;
    }
    return *v;
}

static double hand_pot(Hc *c) {
    double sum = 0;
    Card k;
    CS_FOREACH(k, c->is->hand) sum += card_pot(c, k);
    return sum;
}

/* --- Entscheidungen ---------------------------------------------------------- */

static Action decide_bid(Hc *c, const Action *legal, int nl) {
    double est = hand_pot(c) + c->P->bid_shift;
    int best = 0;
    double bd = 1e9;
    for (int i = 0; i < nl; i++) {
        double d = fabs(legal[i].arg - est);
        if (d < bd - 1e-12) { bd = d; best = i; }
    }
    return legal[best];
}

static Action decide_trump(Hc *c, const Action *legal, int nl) {
    double score[NUM_SUITS] = {0};
    int cnt[NUM_SUITS] = {0};
    Card k;
    CS_FOREACH(k, c->is->hand) {
        if (!card_is_number(k)) continue;
        int s = card_suit(k);
        double v = card_value(k) / 13.0;
        score[s] += 2.0 * v * v;
        cnt[s]++;
    }
    int best = -1;
    double bs = -1;
    for (int i = 0; i < nl; i++) {
        if (legal[i].arg < 0 || legal[i].arg >= NUM_SUITS) continue;
        int s = legal[i].arg;
        double sc = score[s] + 0.35 * cnt[s];
        if (sc > bs + 1e-12) { bs = sc; best = i; }
    }
    return best >= 0 ? legal[best] : legal[0];
}

/* Wert einer Karte für die Weitergabe/den Abwurf: Gefahr (Chance, ungewollt zu gewinnen); sichere Verlierer negativ. */
static double danger_of(Hc *c, Card card, int var) {
    switch (card_kind(card)) {
    case KIND_JESTER: return -1.0;
    case KIND_FAIRY: return -2.0;
    case KIND_BOMB: return -3.0;
    case KIND_SHAPESHIFTER: return var == GW_AS_JESTER ? -2.0 : c->P->p_shapeshifter;
    case KIND_JUGGLER:
    case KIND_CLOUD: return 0.5 * card_pot(c, card);
    default: return card_pot(c, card);
    }
}

static Action decide_pass(Hc *c, const Action *legal, int nl) {
    const InfoState *is = c->is;
    double need = is->bids[c->me] - (int)is->tricks_won[c->me];
    double surplus = hand_pot(c) - need;
    int best = 0;
    double bv = -1e9;
    for (int i = 0; i < nl; i++) {
        Card card = legal[i].card;
        double v;
        if (surplus > c->P->pass_surplus) v = danger_of(c, card, GW_AS_JESTER);                  /* gefährlichste Karte abgeben */
        else v = card_kind(card) == KIND_BOMB ? 1e3 : -card_pot(c, card);             /* Ballast abgeben */
        if (v > bv + 1e-12) { bv = v; best = i; }
    }
    return legal[best];
}

static Action decide_cloud(Hc *c, const Action *legal, int nl) {
    const InfoState *is = c->is;
    double expected = (int)is->tricks_won[c->me] + hand_pot(c);
    int want = expected > is->bids[c->me] ? 1 : -1;
    for (int i = 0; i < nl; i++)
        if (legal[i].arg == want) return legal[i];
    return legal[0];
}

typedef struct {
    double pw, pot, danger;
    bool bomb;
} Cand;

static Action decide_play(Hc *c, const Action *legal, int nl) {
    const InfoState *is = c->is;
    const HeuParams *P = c->P;
    int need = is->bids[c->me] - (int)is->tricks_won[c->me];
    bool want_win = need > 0, strict = need >= c->tl;
    Cand cd[MAX_LEGAL_ACTIONS];
    for (int i = 0; i < nl; i++) {
        Card card = legal[i].card;
        uint8_t var = (card == CARD_JUGGLER || card == CARD_CLOUD || card == CARD_SHAPESHIFTER) ? (uint8_t)legal[i].arg : 0;
        cd[i].bomb = card == CARD_BOMB;
        cd[i].pw = win_prob(c, is->trick_card, is->trick_var, is->trick_len, card, var, false);
        cd[i].pot = card_pot(c, card);
        cd[i].danger = danger_of(c, card, var);
    }
    int best = -1;
    if (want_win) {
        for (int i = 0; i < nl; i++) { /* billigste Karte, die wahrscheinlich gewinnt */
            if (cd[i].pw < P->win_thr) continue;
            if (best < 0 || cd[i].pot < cd[best].pot - 1e-12 ||
                (fabs(cd[i].pot - cd[best].pot) <= 1e-12 && cd[i].pw > cd[best].pw + 1e-12))
                best = i;
        }
        if (best < 0 && !strict) { /* später ist noch Luft: wertlose Karte abwerfen, Bombe nur zuletzt */
            for (int i = 0; i < nl; i++) {
                if (best < 0 || (cd[best].bomb && !cd[i].bomb) ||
                    (cd[i].bomb == cd[best].bomb &&
                     (cd[i].pot < cd[best].pot - 1e-12 ||
                      (fabs(cd[i].pot - cd[best].pot) <= 1e-12 && cd[i].pw > cd[best].pw + 1e-12))))
                    best = i;
            }
        }
        if (best < 0) { /* alles auf eine Karte: größte Chance, bei Gleichstand die billigere */
            for (int i = 0; i < nl; i++)
                if (best < 0 || (!cd[i].bomb && cd[best].bomb) ||
                    (cd[i].bomb == cd[best].bomb &&
                     (cd[i].pw > cd[best].pw + 1e-12 ||
                      (fabs(cd[i].pw - cd[best].pw) <= 1e-12 && cd[i].pot < cd[best].pot))))
                    best = i;
        }
    } else {
        for (int i = 0; i < nl; i++) { /* gefährlichste Karte, die sicher verliert */
            if (cd[i].pw > P->lose_thr) continue;
            if (best < 0 || cd[i].danger > cd[best].danger + 1e-12 ||
                (fabs(cd[i].danger - cd[best].danger) <= 1e-12 && cd[i].pw < cd[best].pw - 1e-12))
                best = i;
        }
        if (best < 0) {
            for (int i = 0; i < nl && best < 0; i++)
                if (cd[i].bomb) best = i; /* kein sicherer Verlierer: die Bombe zerstört den Stich */
        }
        if (best < 0) {
            for (int i = 0; i < nl; i++)
                if (best < 0 || cd[i].pw < cd[best].pw - 1e-12 ||
                    (fabs(cd[i].pw - cd[best].pw) <= 1e-12 && cd[i].pot < cd[best].pot))
                    best = i;
        }
    }
    return legal[best < 0 ? 0 : best];
}

Action heuristic_choose(const HeuParams *params, const InfoState *is) {
    if (!params) params = &DEFAULT_PARAMS;
    Action legal[MAX_LEGAL_ACTIONS];
    int nl = infostate_legal_own_actions(is, legal);
    assert(nl > 0);
    if (nl == 1) return legal[0];
    Hc c;
    hc_init(&c, is, params);
    switch (is->phase) {
    case PHASE_BIDDING: return decide_bid(&c, legal, nl);
    case PHASE_TRUMP_CHOICE:
    case PHASE_WEREWOLF_CHOICE: return decide_trump(&c, legal, nl);
    case PHASE_PLAY: return decide_play(&c, legal, nl);
    case PHASE_JUGGLER_PASS: return decide_pass(&c, legal, nl);
    case PHASE_CLOUD_ADJUST: return decide_cloud(&c, legal, nl);
    default: return legal[0];
    }
}

Action heuristic_choose_oracle(const HeuParams *params, const RoundState *truth, const InfoState *is) {
    InfoState o = *is;
    int n = o.cfg.players;
    for (int p = 0; p < n; p++) {
        if (p == o.me) continue;
        o.known[p] = truth->hands[p];
        o.void_suits[p] = 0;
        for (int s = 0; s < NUM_SUITS; s++)
            if (!(truth->hands[p] & cs_suit_mask(s))) o.void_suits[p] |= (uint8_t)(1u << s);
    }
    o.unknown = truth->stack;
    return heuristic_choose(params, &o);
}

/* Füllt aus dem Rundenzustand die Sicht des Spielers `me` mit perfekter Information (alle Hände sicher bekannt, der
 * Stapel ist der Rest). Nur die Felder, die die Heuristik liest; kein Stichverlauf (`tricks`). */
static void view_from_truth(InfoState *o, const RoundState *t, int me, bool own_view) {
    int n = t->cfg.players;
    memset(o, 0, sizeof *o);
    o->cfg = t->cfg;
    o->me = (uint8_t)me;
    o->round = t->round;
    o->dealer = t->dealer;
    o->phase = t->phase;
    o->current = (uint8_t)me;
    o->leader = t->leader;
    o->trick_len = t->trick_len;
    o->tricks_played = t->tricks_played;
    o->bomb_tricks = t->bomb_tricks;
    o->bids_made = t->bids_made;
    o->pass_count = t->pass_count;
    o->werewolf_player = t->werewolf_player;
    o->trump_card = t->trump_card;
    o->stack_size = (uint8_t)cs_count(t->stack);
    o->trump = t->trump;
    o->trick_suit = t->trick_suit;
    o->trick_free = t->trick_free;
    o->juggler_pending = t->juggler_pending;
    o->cloud_pending = t->cloud_pending;
    memcpy(o->bids, t->bids, sizeof o->bids);
    memcpy(o->tricks_won, t->tricks_won, sizeof o->tricks_won);
    memcpy(o->trick_card, t->trick_card, sizeof o->trick_card);
    memcpy(o->trick_var, t->trick_var, sizeof o->trick_var);
    o->played = t->played;
    o->out = t->out;
    o->hand = t->hands[me];
    o->pass_pick = t->pass_pick[me];
    o->given = o->received = CARD_NONE;
    if (own_view) {
        /* Sicht des Spielers vor dem ersten Stich: nur die eigene Hand ist bekannt; nach dem Werwolf-Tausch liegt die
         * Trumpfkarte öffentlich bei dessen Besitzer. */
        CardSet unk = rule_deck(&t->cfg) & ~t->hands[me] & ~t->out;
        if (card_is_valid(t->trump_card)) unk = cs_remove(unk, t->trump_card);
        if (t->werewolf_player != NO_PLAYER && t->werewolf_player != me && card_is_valid(t->trump_card)) {
            o->known[t->werewolf_player] = cs_single(t->trump_card);
        }
        o->unknown = unk;
        return;
    }
    for (int p = 0; p < n; p++) {
        if (p == me) continue;
        o->known[p] = t->hands[p];
        for (int s = 0; s < NUM_SUITS; s++)
            if (!(t->hands[p] & cs_suit_mask(s))) o->void_suits[p] |= (uint8_t)(1u << s);
    }
    o->unknown = t->stack;
}

Action heuristic_choose_truth_ex(const HeuParams *params, const RoundState *truth, bool realistic_bids) {
    InfoState o;
    view_from_truth(&o, truth, truth->current, realistic_bids && truth->phase == PHASE_BIDDING);
    return heuristic_choose(params, &o);
}

Action heuristic_choose_truth(const HeuParams *params, const RoundState *truth) {
    return heuristic_choose_truth_ex(params, truth, false);
}

double heuristic_bid_estimate(const HeuParams *params, const InfoState *is) {
    if (!params) params = &DEFAULT_PARAMS;
    Hc c;
    hc_init(&c, is, params);
    return hand_pot(&c) + params->bid_shift;
}

double heuristic_expected_tricks(const HeuParams *params, const InfoState *is) {
    if (!params) params = &DEFAULT_PARAMS;
    Hc c;
    hc_init(&c, is, params);
    return hand_pot(&c);
}
