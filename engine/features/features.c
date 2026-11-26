#include "features/features.h"

#include <stdatomic.h>
#include <string.h>

/* Aufbau des Vektors: die Blöcke stehen in der Reihenfolge der Schreibfunktionen in `encode_impl`. Ein Layout-Lauf
 * auf einem Dummy-Zustand zeichnet Blockart und Lage für `features_permute_vector` auf. */

enum { BLK_CARDS = 0, BLK_SUITS = 1 };
typedef struct {
    int off;
    int kind;
} Block;
enum { MAX_BLOCKS = 64 };

typedef struct {
    float *out;
    int off;
    Block *blocks;      /* nur im Layout-Lauf */
    int nblocks;
} Wr;

static void w_cards(Wr *w, CardSet s) {
    if (w->blocks) w->blocks[w->nblocks++] = (Block){w->off, BLK_CARDS};
    for (int c = 0; c < NUM_CARDS; c++) w->out[w->off + c] = cs_contains(s, (Card)c) ? 1.0f : 0.0f;
    w->off += NUM_CARDS;
}
static void w_suits(Wr *w, unsigned bits) {
    if (w->blocks) w->blocks[w->nblocks++] = (Block){w->off, BLK_SUITS};
    for (int s = 0; s < NUM_SUITS; s++) w->out[w->off + s] = (bits >> s) & 1u ? 1.0f : 0.0f;
    w->off += NUM_SUITS;
}
static void w_f(Wr *w, float v) { w->out[w->off++] = v; }
static void w_b(Wr *w, bool v) { w->out[w->off++] = v ? 1.0f : 0.0f; }
static void w_onehot(Wr *w, int n, int idx) {
    for (int i = 0; i < n; i++) w->out[w->off + i] = i == idx ? 1.0f : 0.0f;
    w->off += n;
}
static void w_zeros(Wr *w, int n) {
    for (int i = 0; i < n; i++) w->out[w->off + i] = 0.0f;
    w->off += n;
}

static inline int rel(int p, int me, int n) { return ((p - me) % n + n) % n; }
static inline int abs_seat(int j, int me, int n) { return (me + j) % n; }

static void encode_impl(const InfoState *is, Wr *w) {
    int n = is->cfg.players, me = is->me;
    if (n < MIN_PLAYERS || n > MAX_PLAYERS) n = MIN_PLAYERS;
    if (me >= n) me = 0;

    /* Karten */
    w_cards(w, is->hand);
    w_cards(w, is->played);
    w_cards(w, is->unknown);
    w_cards(w, is->out);
    w_cards(w, cs_single(is->given));
    w_cards(w, cs_single(is->received));
    w_cards(w, cs_single(is->pass_pick));
    w_cards(w, cs_single(is->trump_card));
    for (int j = 1; j < MAX_PLAYERS; j++) w_cards(w, j < n ? is->known[abs_seat(j, me, n)] : CARDSET_EMPTY);

    /* Laufender Stich: Positionen in Spielreihenfolge ab Eröffner */
    for (int i = 0; i < MAX_PLAYERS - 1; i++) {
        bool has = i < is->trick_len && i < MAX_PLAYERS;
        Card c = has ? is->trick_card[i] : CARD_NONE;
        w_cards(w, has ? cs_single(c) : CARDSET_EMPTY);
        bool suit_var = has && (c == CARD_JUGGLER || c == CARD_CLOUD);
        w_suits(w, suit_var && is->trick_var[i] < NUM_SUITS ? 1u << is->trick_var[i] : 0u);
        bool sw = has && c == CARD_SHAPESHIFTER;
        w_b(w, sw && is->trick_var[i] == GW_AS_WIZARD);
        w_b(w, sw && is->trick_var[i] == GW_AS_JESTER);
    }

    /* Farben */
    w_suits(w, is->trick_suit >= 0 && is->trick_suit < NUM_SUITS ? 1u << is->trick_suit : 0u);
    w_suits(w, is->trump >= 0 && is->trump < NUM_SUITS ? 1u << is->trump : 0u);
    for (int j = 1; j < MAX_PLAYERS; j++) w_suits(w, j < n ? is->void_suits[abs_seat(j, me, n)] & 0xFu : 0u);

    /* Skalare */
    w_b(w, is->trump == SUIT_NONE);
    w_b(w, is->phase <= PHASE_WEREWOLF_CHOICE);               /* Trumpf noch nicht gewählt */
    w_b(w, is->trick_suit == SUIT_NONE);
    w_b(w, is->trick_free);
    w_onehot(w, MAX_PLAYERS + 1, is->trick_len <= MAX_PLAYERS ? is->trick_len : 0);
    w_f(w, (float)is->round / 20.0f);
    w_f(w, (float)(is->round - is->tricks_played - 0) / 20.0f);   /* Stiche, die noch auszuspielen sind (inkl. Bomben-Stiche) */
    w_f(w, (float)is->tricks_played / 20.0f);
    w_f(w, (float)is->bomb_tricks / 20.0f);
    w_f(w, (float)infostate_hand_size(is, me) / 20.0f);
    w_f(w, (float)is->stack_size / 60.0f);
    w_f(w, (float)cs_count(is->unknown) / 60.0f);
    w_onehot(w, 4, n - MIN_PLAYERS);
    w_f(w, (float)is->bids_made / 6.0f);
    w_f(w, (float)is->pass_count / 6.0f);
    w_onehot(w, 7, is->phase < 7 ? is->phase : 0);
    w_b(w, is->juggler_pending);
    w_b(w, is->cloud_pending);
    w_onehot(w, MAX_PLAYERS, is->leader < n ? rel(is->leader, me, n) : 0);
    w_onehot(w, MAX_PLAYERS, is->dealer < n ? rel(is->dealer, me, n) : 0);
    w_onehot(w, MAX_PLAYERS + 1, is->werewolf_player < n ? rel(is->werewolf_player, me, n) : MAX_PLAYERS);
    w_b(w, is->cfg.house_rule);
    for (int b = 0; b < 7; b++) w_b(w, (is->cfg.special_mask >> b) & 1u);

    int sum_bids = 0;
    for (int p = 0; p < n; p++)
        if (is->bids[p] >= 0) sum_bids += is->bids[p];
    w_f(w, (float)sum_bids / 20.0f);
    w_f(w, (float)(sum_bids - is->round) / 20.0f);

    /* Je Sitz (relativ): Ansage, Stiche, Bedarf, Handgröße */
    for (int j = 0; j < MAX_PLAYERS; j++) {
        if (j >= n) { w_zeros(w, 8); continue; }
        int p = abs_seat(j, me, n);
        bool has = is->bids[p] >= 0;
        int bid = has ? is->bids[p] : 0, won = is->tricks_won[p];
        w_b(w, true);
        w_b(w, has);
        w_f(w, (float)bid / 20.0f);
        w_f(w, (float)won / 20.0f);
        w_f(w, has ? (float)(bid - won) / 20.0f : 0.0f);
        w_b(w, has && won > bid);
        w_b(w, has && won == bid);
        w_f(w, (float)infostate_hand_size(is, p) / 20.0f);
    }
}

/* Vollinfo-Kodierung: alle Hände bekannt (Sitze relativ zur Perspektive). */
static void encode_full_impl(const RoundState *s, int perspective, Wr *w) {
    int n = s->cfg.players, me = perspective;
    if (n < MIN_PLAYERS || n > MAX_PLAYERS) n = MIN_PLAYERS;
    if (me < 0 || me >= n) me = 0;
    int trick_len = s->trick_len <= MAX_PLAYERS ? s->trick_len : 0;

    /* Karten: je Sitz die Hand, gespielte, aus dem Spiel, offene Trumpfkarte */
    for (int j = 0; j < MAX_PLAYERS; j++) w_cards(w, j < n ? s->hands[abs_seat(j, me, n)] : CARDSET_EMPTY);
    w_cards(w, s->played);
    w_cards(w, s->out);
    w_cards(w, cs_single(s->trump_card));

    /* Laufender Stich: Positionen in Spielreihenfolge ab Eröffner */
    for (int i = 0; i < MAX_PLAYERS - 1; i++) {
        bool has = i < trick_len;
        Card c = has ? s->trick_card[i] : CARD_NONE;
        w_cards(w, has ? cs_single(c) : CARDSET_EMPTY);
        bool suit_var = has && (c == CARD_JUGGLER || c == CARD_CLOUD);
        w_suits(w, suit_var && s->trick_var[i] < NUM_SUITS ? 1u << s->trick_var[i] : 0u);
        bool sw = has && c == CARD_SHAPESHIFTER;
        w_b(w, sw && s->trick_var[i] == GW_AS_WIZARD);
        w_b(w, sw && s->trick_var[i] == GW_AS_JESTER);
    }

    /* Farben */
    w_suits(w, s->trick_suit >= 0 && s->trick_suit < NUM_SUITS ? 1u << s->trick_suit : 0u);
    w_suits(w, s->trump >= 0 && s->trump < NUM_SUITS ? 1u << s->trump : 0u);

    /* Skalare */
    int total_tricks = s->round;
    w_b(w, s->trump == SUIT_NONE);
    w_b(w, s->phase <= PHASE_WEREWOLF_CHOICE);
    w_b(w, s->trick_suit == SUIT_NONE);
    w_b(w, s->trick_free);
    w_onehot(w, MAX_PLAYERS + 1, trick_len);
    w_f(w, (float)s->round / 20.0f);
    w_f(w, (float)(total_tricks - s->tricks_played) / 20.0f);
    w_f(w, (float)s->tricks_played / 20.0f);
    w_f(w, (float)s->bomb_tricks / 20.0f);
    w_f(w, (float)cs_count(s->stack) / 60.0f);
    w_onehot(w, 4, n - MIN_PLAYERS);
    w_f(w, (float)s->bids_made / 6.0f);
    w_f(w, (float)s->pass_count / 6.0f);
    w_onehot(w, 7, s->phase < 7 ? s->phase : 0);
    w_b(w, s->juggler_pending);
    w_b(w, s->cloud_pending);
    w_onehot(w, MAX_PLAYERS, s->phase != PHASE_ROUND_OVER && s->current < n ? rel(s->current, me, n) : 0);   /* wer am Zug ist */
    w_onehot(w, MAX_PLAYERS, s->leader < n ? rel(s->leader, me, n) : 0);
    w_onehot(w, MAX_PLAYERS, s->dealer < n ? rel(s->dealer, me, n) : 0);
    w_onehot(w, MAX_PLAYERS + 1, s->werewolf_player < n ? rel(s->werewolf_player, me, n) : MAX_PLAYERS);
    w_b(w, s->cfg.house_rule);
    for (int b = 0; b < 7; b++) w_b(w, (s->cfg.special_mask >> b) & 1u);

    int sum_bids = 0;
    for (int p = 0; p < n; p++)
        if (s->bids[p] >= 0) sum_bids += s->bids[p];
    w_f(w, (float)sum_bids / 20.0f);
    w_f(w, (float)(sum_bids - s->round) / 20.0f);

    /* Je Sitz (relativ): Ansage, Stiche, Bedarf, Handgröße */
    for (int j = 0; j < MAX_PLAYERS; j++) {
        if (j >= n) { w_zeros(w, 8); continue; }
        int p = abs_seat(j, me, n);
        bool has = s->bids[p] >= 0;
        int bid = has ? s->bids[p] : 0, won = s->tricks_won[p];
        w_b(w, true);
        w_b(w, has);
        w_f(w, (float)bid / 20.0f);
        w_f(w, (float)won / 20.0f);
        w_f(w, has ? (float)(bid - won) / 20.0f : 0.0f);
        w_b(w, has && won > bid);
        w_b(w, has && won == bid);
        w_f(w, (float)cs_count(s->hands[p]) / 20.0f);
    }
}

typedef struct {
    Block b[MAX_BLOCKS];
    int n, dim;
} Layout;

static Layout g_layout[2];
static _Atomic int g_layout_state[2];   /* 0 = leer, 1 = wird gebaut, 2 = fertig */

/* which: 0 = InfoState-Kodierung, 1 = Vollinfo */
static const Layout *layout_of(int which) {
    int st = atomic_load(&g_layout_state[which]);
    if (st == 2) return &g_layout[which];
    int expect = 0;
    if (atomic_compare_exchange_strong(&g_layout_state[which], &expect, 1)) {
        static float scratch[2][8192];
        Wr w = {scratch[which], 0, g_layout[which].b, 0};
        if (which == 0) {
            InfoState dummy;
            memset(&dummy, 0, sizeof dummy);
            dummy.cfg.players = 3;
            encode_impl(&dummy, &w);
        } else {
            RoundState dummy;
            memset(&dummy, 0, sizeof dummy);
            dummy.cfg.players = 3;
            encode_full_impl(&dummy, 0, &w);
        }
        g_layout[which].n = w.nblocks;
        g_layout[which].dim = w.off;
        atomic_store(&g_layout_state[which], 2);
    } else {
        while (atomic_load(&g_layout_state[which]) != 2) { /* anderer Thread baut */ }
    }
    return &g_layout[which];
}
static const Layout *layout(void) { return layout_of(0); }

int features_dim_actual(void) { return layout()->dim; }
int features_full_dim_actual(void) { return layout_of(1)->dim; }

void features_encode_full(const RoundState *s, int perspective, float *out) {
    Wr w = {out, 0, NULL, 0};
    layout_of(1);
    encode_full_impl(s, perspective, &w);
}

void features_encode(const InfoState *is, float *out) {
    Wr w = {out, 0, NULL, 0};
    layout();
    encode_impl(is, &w);
}

int features_action_mask(const InfoState *is, uint8_t mask[NUM_ACTIONS]) {
    memset(mask, 0, NUM_ACTIONS);
    Action legal[MAX_LEGAL_ACTIONS];
    int n = infostate_legal_own_actions(is, legal);
    for (int i = 0; i < n; i++) {
        int idx = action_to_index(legal[i]);
        if (idx >= 0) mask[idx] = 1;
    }
    return n;
}

/* --- Vertauschung ------------------------------------------------------------------------------------------- */

void features_perm_identity(uint8_t perm[4]) {
    for (int i = 0; i < 4; i++) perm[i] = (uint8_t)i;
}

void features_perm_random(const InfoState *is, Rng *rng, uint8_t perm[4]) {
    features_perm_identity(perm);
    int fixed = (is->trump >= 0 && is->trump < NUM_SUITS) ? is->trump : -1;
    int pool[4], np = 0;
    for (int s = 0; s < NUM_SUITS; s++)
        if (s != fixed) pool[np++] = s;
    uint8_t tgt[4];
    for (int i = 0; i < np; i++) tgt[i] = (uint8_t)pool[i];
    for (int i = np - 1; i > 0; i--) {
        int j = (int)rng_below(rng, (uint64_t)i + 1);
        uint8_t t = tgt[i]; tgt[i] = tgt[j]; tgt[j] = t;
    }
    for (int i = 0; i < np; i++) perm[pool[i]] = tgt[i];
}

Card features_permute_card(Card c, const uint8_t perm[4]) {
    if (!card_is_number(c)) return c;
    return card_make(perm[card_suit(c)], card_value(c));
}

static CardSet permute_set(CardSet s, const uint8_t perm[4]) {
    CardSet r = s & ~(((CardSet)1 << NUM_NUMBER_CARDS) - 1);   /* Sonderkarten bleiben */
    for (int su = 0; su < NUM_SUITS; su++) {
        CardSet m = (((CardSet)1 << NUM_VALUES) - 1) << (su * NUM_VALUES);
        r |= ((s & m) >> (su * NUM_VALUES)) << (perm[su] * NUM_VALUES);
    }
    return r;
}

int features_permute_index(int idx, const uint8_t perm[4]) {
    if (idx < 0 || idx >= NUM_ACTIONS) return -1;
    if (idx < NUM_NUMBER_CARDS) return perm[idx / NUM_VALUES] * NUM_VALUES + idx % NUM_VALUES;
    if (idx < 64) return idx;
    if (idx < 72) {   /* Jongleur/Wolke × Farbe */
        int base = idx < 68 ? 64 : 68;
        return base + perm[idx - base];
    }
    if (idx < ACT_TRUMP_BASE) return idx;
    if (idx < ACT_TRUMP_BASE + NUM_SUITS) return ACT_TRUMP_BASE + perm[idx - ACT_TRUMP_BASE];
    if (idx < ACT_PASS_BASE) return idx;
    if (idx < ACT_PASS_BASE + NUM_NUMBER_CARDS) return ACT_PASS_BASE + features_permute_card((Card)(idx - ACT_PASS_BASE), perm);
    return idx;
}

void features_permute_infostate(const InfoState *in, const uint8_t perm[4], InfoState *out) {
    *out = *in;
    out->trump_card = features_permute_card(in->trump_card, perm);
    if (in->trump >= 0 && in->trump < NUM_SUITS) out->trump = (int8_t)perm[in->trump];
    if (in->trick_suit >= 0 && in->trick_suit < NUM_SUITS) out->trick_suit = (int8_t)perm[in->trick_suit];
    out->played = permute_set(in->played, perm);
    out->out = permute_set(in->out, perm);
    out->hand = permute_set(in->hand, perm);
    out->unknown = permute_set(in->unknown, perm);
    out->pass_pick = features_permute_card(in->pass_pick, perm);
    out->given = features_permute_card(in->given, perm);
    out->received = features_permute_card(in->received, perm);
    for (int p = 0; p < MAX_PLAYERS; p++) {
        out->known[p] = permute_set(in->known[p], perm);
        unsigned v = 0;
        for (int s = 0; s < NUM_SUITS; s++)
            if ((in->void_suits[p] >> s) & 1u) v |= 1u << perm[s];
        out->void_suits[p] = (uint8_t)v;
        out->trick_card[p] = features_permute_card(in->trick_card[p], perm);
        Card c = in->trick_card[p];
        if ((c == CARD_JUGGLER || c == CARD_CLOUD) && in->trick_var[p] < NUM_SUITS) out->trick_var[p] = perm[in->trick_var[p]];
    }
    for (int t = 0; t < MAX_ROUND_CARDS; t++) {
        for (int p = 0; p < MAX_PLAYERS; p++) {
            Card c = in->tricks[t].cards[p];
            out->tricks[t].cards[p] = features_permute_card(c, perm);
            if ((c == CARD_JUGGLER || c == CARD_CLOUD) && in->tricks[t].vars[p] < NUM_SUITS)
                out->tricks[t].vars[p] = perm[in->tricks[t].vars[p]];
        }
    }
}

void features_permute_vector(const float *in, const uint8_t perm[4], float *out) {
    memcpy(out, in, sizeof(float) * FEATURE_DIM);
    const Layout *l = layout();
    for (int b = 0; b < l->n; b++) {
        int o = l->b[b].off;
        if (l->b[b].kind == BLK_CARDS) {
            for (int c = 0; c < NUM_NUMBER_CARDS; c++) out[o + perm[c / NUM_VALUES] * NUM_VALUES + c % NUM_VALUES] = in[o + c];
        } else {
            for (int s = 0; s < NUM_SUITS; s++) out[o + perm[s]] = in[o + s];
        }
    }
}

/* --- Vollinfo: Vertauschung ------------------------------------------------------------------------------------ */

void features_perm_random_full(const RoundState *s, Rng *rng, uint8_t perm[4]) {
    features_perm_identity(perm);
    int fixed = (s->trump >= 0 && s->trump < NUM_SUITS) ? s->trump : -1;
    int pool[4], np = 0;
    for (int su = 0; su < NUM_SUITS; su++)
        if (su != fixed) pool[np++] = su;
    uint8_t tgt[4];
    for (int i = 0; i < np; i++) tgt[i] = (uint8_t)pool[i];
    for (int i = np - 1; i > 0; i--) {
        int j = (int)rng_below(rng, (uint64_t)i + 1);
        uint8_t t = tgt[i]; tgt[i] = tgt[j]; tgt[j] = t;
    }
    for (int i = 0; i < np; i++) perm[pool[i]] = tgt[i];
}

void features_permute_roundstate(const RoundState *in, const uint8_t perm[4], RoundState *out) {
    *out = *in;
    for (int p = 0; p < MAX_PLAYERS; p++) {
        out->hands[p] = permute_set(in->hands[p], perm);
        out->trick_card[p] = features_permute_card(in->trick_card[p], perm);
        out->pass_pick[p] = features_permute_card(in->pass_pick[p], perm);
        Card c = in->trick_card[p];
        if ((c == CARD_JUGGLER || c == CARD_CLOUD) && in->trick_var[p] < NUM_SUITS) out->trick_var[p] = perm[in->trick_var[p]];
    }
    out->stack = permute_set(in->stack, perm);
    out->played = permute_set(in->played, perm);
    out->out = permute_set(in->out, perm);
    out->trump_card = features_permute_card(in->trump_card, perm);
    if (in->trump >= 0 && in->trump < NUM_SUITS) out->trump = (int8_t)perm[in->trump];
    if (in->trick_suit >= 0 && in->trick_suit < NUM_SUITS) out->trick_suit = (int8_t)perm[in->trick_suit];
}

void features_permute_vector_full(const float *in, const uint8_t perm[4], float *out) {
    memcpy(out, in, sizeof(float) * FULL_FEATURE_DIM);
    const Layout *l = layout_of(1);
    for (int b = 0; b < l->n; b++) {
        int o = l->b[b].off;
        if (l->b[b].kind == BLK_CARDS) {
            for (int c = 0; c < NUM_NUMBER_CARDS; c++) out[o + perm[c / NUM_VALUES] * NUM_VALUES + c % NUM_VALUES] = in[o + c];
        } else {
            for (int su = 0; su < NUM_SUITS; su++) out[o + perm[su]] = in[o + su];
        }
    }
}
