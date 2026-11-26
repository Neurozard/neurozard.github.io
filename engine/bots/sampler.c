#include "bots/sampler.h"

#include <math.h>
#include <string.h>

#include "bots/heuristic.h"

void sampler_stats_add(SamplerStats *to, const SamplerStats *from) {
    to->draws += from->draws;
    to->restarts += from->restarts;
    to->backtracks += from->backtracks;
    to->failures += from->failures;
}

/* --- Zuordnungsproblem ------------------------------------------------------------------------------------------- */

/* Gruppen: 0 … n−1 die Spieler (der eigene hat Kapazität 0), n der Reststapel. */
typedef struct {
    int n, ng;
    int ncards;
    Card card[NUM_CARDS];
    uint8_t mask[NUM_CARDS];   /* erlaubte Gruppen je Karte (Bit g) */
    int8_t grp[NUM_CARDS];     /* zugeordnete Gruppe, −1 = noch keine */
    int cap0[MAX_PLAYERS + 1]; /* Plätze je Gruppe zu Beginn */
} Prob;

static bool prob_init(Prob *P, const InfoState *is) {
    int n = is->cfg.players;
    P->n = n;
    P->ng = n + 1;
    memset(P->cap0, 0, sizeof P->cap0);
    int total = 0;
    for (int p = 0; p < n; p++) {
        if (p == is->me) continue;
        int need = infostate_hand_size(is, p) - cs_count(is->known[p]);
        if (need < 0) return false;
        P->cap0[p] = need;
        total += need;
    }
    P->cap0[n] = is->stack_size;
    total += is->stack_size;
    P->ncards = 0;
    Card c;
    CS_FOREACH(c, is->unknown) {
        uint8_t m = 0;
        for (int g = 0; g < n; g++) {
            if (P->cap0[g] <= 0) continue;
            if (card_is_number(c) && ((is->void_suits[g] >> card_suit(c)) & 1)) continue;
            m |= (uint8_t)(1u << g);
        }
        if (P->cap0[n] > 0) m |= (uint8_t)(1u << n);
        /* R-09: Ein Werwolf auf einer Hand wird vor den Ansagen getauscht; ist er noch im Spiel und unbekannt, liegt er
         * im Stapel (und wird nie ausgespielt). */
        if (c == CARD_WEREWOLF) m &= (uint8_t)(1u << n);
        P->card[P->ncards] = c;
        P->mask[P->ncards] = m;
        P->grp[P->ncards] = -1;
        P->ncards++;
    }
    return total == P->ncards;
}

/* Schritt-für-Schritt-Zuordnung: Karten mit den wenigsten erlaubten Gruppen zuerst (Gleichstand: zufällige Reihenfolge),
 * Gruppe mit Wahrscheinlichkeit proportional zur freien Kapazität. false bei Sackgasse. */
static bool greedy_assign(Prob *P, Rng *rng) {
    int caps[MAX_PLAYERS + 1];
    memcpy(caps, P->cap0, sizeof caps);
    uint8_t perm[NUM_CARDS], order[NUM_CARDS];
    int nc = P->ncards;
    for (int i = 0; i < nc; i++) perm[i] = (uint8_t)i;
    rng_shuffle_u8(rng, perm, (size_t)nc);
    int k = 0;
    for (int bits = 1; bits <= P->ng; bits++)
        for (int i = 0; i < nc; i++)
            if (__builtin_popcount(P->mask[perm[i]]) == bits) order[k++] = perm[i];
    for (int t = 0; t < nc; t++) {
        int i = order[t];
        int tot = 0;
        for (int g = 0; g < P->ng; g++)
            if ((P->mask[i] >> g) & 1) tot += caps[g];
        if (tot == 0) return false;
        int r = (int)rng_below(rng, (uint64_t)tot);
        int chosen = -1;
        for (int g = 0; g < P->ng; g++) {
            if (!((P->mask[i] >> g) & 1) || caps[g] == 0) continue;
            if (r < caps[g]) { chosen = g; break; }
            r -= caps[g];
        }
        P->grp[i] = (int8_t)chosen;
        caps[chosen]--;
    }
    return true;
}

/* Vollständiges Backtracking mit der Regel „am stärksten eingeschränkte Karte zuerst“ und zufälliger Gruppenreihenfolge. */
typedef struct {
    Prob *P;
    Rng *rng;
    int caps[MAX_PLAYERS + 1];
    long nodes;
} Dfs;

static bool dfs_rec(Dfs *D, int done) {
    Prob *P = D->P;
    if (done == P->ncards) return true;
    if (++D->nodes > 2000000) return false;
    int best = -1, bestn = 99;
    for (int i = 0; i < P->ncards; i++) {
        if (P->grp[i] >= 0) continue;
        int cnt = 0;
        for (int g = 0; g < P->ng; g++)
            if (((P->mask[i] >> g) & 1) && D->caps[g] > 0) cnt++;
        if (cnt < bestn) { bestn = cnt; best = i; if (cnt <= 1) break; }
    }
    if (best < 0 || bestn == 0) return false;
    uint8_t gs[MAX_PLAYERS + 1];
    int ngs = 0;
    for (int g = 0; g < P->ng; g++)
        if (((P->mask[best] >> g) & 1) && D->caps[g] > 0) gs[ngs++] = (uint8_t)g;
    rng_shuffle_u8(D->rng, gs, (size_t)ngs);
    for (int k = 0; k < ngs; k++) {
        int g = gs[k];
        P->grp[best] = (int8_t)g;
        D->caps[g]--;
        if (dfs_rec(D, done + 1)) return true;
        D->caps[g]++;
        P->grp[best] = -1;
    }
    return false;
}

static bool backtrack_assign(Prob *P, Rng *rng) {
    Dfs D = {P, rng, {0}, 0};
    memcpy(D.caps, P->cap0, sizeof D.caps);
    for (int i = 0; i < P->ncards; i++) P->grp[i] = -1;
    return dfs_rec(&D, 0);
}

/* Markov-Kette: Tausch einer Karte aus einer Gegnerhand mit einer beliebigen anderen Karte. Die Menge der Handkarten hat
 * immer dieselbe Größe H, der Vorschlag ist symmetrisch; erlaubt sind nur Tausche, nach denen beide Karten zulässig sind. */
static void mix_swaps(Prob *P, Rng *rng) {
    int hpos[NUM_CARDS], H = 0;
    for (int i = 0; i < P->ncards; i++)
        if (P->grp[i] != P->n) hpos[H++] = i;
    if (H == 0 || P->ncards < 2) return;
    int steps = 4 * H + 16;
    for (int s = 0; s < steps; s++) {
        int hi = (int)rng_below(rng, (uint64_t)H);
        int i = hpos[hi];
        int j = (int)rng_below(rng, (uint64_t)P->ncards);
        int gi = P->grp[i], gj = P->grp[j];
        if (gi == gj) continue;
        if (!((P->mask[i] >> gj) & 1) || !((P->mask[j] >> gi) & 1)) continue;
        P->grp[i] = (int8_t)gj;
        P->grp[j] = (int8_t)gi;
        if (gj == P->n) hpos[hi] = j; /* j kommt aus dem Stapel in eine Hand, i geht in den Stapel */
    }
}

bool sampler_deal(const InfoState *is, Rng *rng, CardSet hands[MAX_PLAYERS], CardSet *stack, SamplerStats *st) {
    Prob P;
    if (st) st->draws++;
    if (!prob_init(&P, is)) {
        if (st) st->failures++;
        return false;
    }
    bool ok = false;
    for (int attempt = 0; attempt < SAMPLER_MAX_RESTARTS && !ok; attempt++) {
        if (attempt > 0 && st) st->restarts++;
        ok = greedy_assign(&P, rng);
    }
    if (!ok) {
        if (st) st->backtracks++;
        ok = backtrack_assign(&P, rng);
    }
    if (!ok) {
        if (st) st->failures++;
        return false;
    }
    mix_swaps(&P, rng);
    int n = is->cfg.players;
    for (int p = 0; p < n; p++) hands[p] = p == is->me ? CARDSET_EMPTY : is->known[p];
    *stack = CARDSET_EMPTY;
    for (int i = 0; i < P.ncards; i++) {
        if (P.grp[i] == n) *stack = cs_add(*stack, P.card[i]);
        else hands[P.grp[i]] = cs_add(hands[P.grp[i]], P.card[i]);
    }
    return true;
}

void sampler_build_world(const InfoState *is, const CardSet hands[MAX_PLAYERS], CardSet stack, RoundState *out) {
    int as = is->phase == PHASE_JUGGLER_PASS ? is->me : is->current;
    infostate_shadow(is, out, as);
    for (int p = 0; p < is->cfg.players; p++)
        if (p != is->me) out->hands[p] = hands[p];
    out->stack = stack;
}

bool sampler_draw(const InfoState *is, Rng *rng, RoundState *out, SamplerStats *st) {
    CardSet hands[MAX_PLAYERS], stack;
    if (!sampler_deal(is, rng, hands, &stack, st)) return false;
    sampler_build_world(is, hands, stack, out);
    return true;
}

/* --- Ansage-Gewichtung ------------------------------------------------------------------------------------------- */

static bool has_bid(const InfoState *is, int p) {
    int n = is->cfg.players;
    if (is->phase < PHASE_BIDDING) return false;
    if (is->phase > PHASE_BIDDING) return true;
    int pos = (p - (is->dealer + 1) % n + n) % n;
    return pos < is->bids_made;
}

/* Karten, die Spieler p in dieser Runde schon gespielt hat (abgeschlossene Stiche und laufender Stich). */
static CardSet cards_played_by(const InfoState *is, int p) {
    int n = is->cfg.players;
    CardSet s = CARDSET_EMPTY;
    for (int t = 0; t < is->tricks_played; t++) {
        const TrickRecord *tr = &is->tricks[t];
        int pos = (p - tr->leader + n) % n;
        if (card_is_valid(tr->cards[pos])) s = cs_add(s, tr->cards[pos]);
    }
    int pos = (p - is->leader + n) % n;
    if (pos < is->trick_len && card_is_valid(is->trick_card[pos])) s = cs_add(s, is->trick_card[pos]);
    return s;
}

double sampler_bid_weight(const InfoState *is, const RoundState *world, double sigma) {
    int n = is->cfg.players;
    double w = 1.0;
    CardSet deck = rule_deck(&is->cfg);
    for (int p = 0; p < n; p++) {
        if (p == is->me || !has_bid(is, p)) continue;
        CardSet orig = world->hands[p] | cards_played_by(is, p);
        if (cs_count(orig) != is->round) continue; /* Jongleur-Tausch o. Ä.: Ausgangshand nicht rekonstruierbar */
        InfoState v;
        memset(&v, 0, sizeof v);
        v.cfg = is->cfg;
        v.me = (uint8_t)p;
        v.round = is->round;
        v.dealer = is->dealer;
        v.phase = PHASE_BIDDING;
        v.current = (uint8_t)p;
        v.leader = (uint8_t)((is->dealer + 1) % n);
        v.werewolf_player = NO_PLAYER;
        v.trump_card = is->trump_card;
        v.trump = is->trump;
        v.trick_suit = SUIT_NONE;
        v.hand = orig;
        v.out = is->out;
        CardSet unk = deck & ~orig & ~is->out;
        if (card_is_valid(is->trump_card)) unk = cs_remove(unk, is->trump_card);
        v.unknown = unk;
        v.pass_pick = v.given = v.received = CARD_NONE;
        memset(v.trick_card, CARD_NONE, sizeof v.trick_card);
        double mu = heuristic_bid_estimate(NULL, &v);
        double d = (is->bids[p] - mu) / sigma;
        w *= exp(-0.5 * d * d);
    }
    return w < 1e-9 ? 1e-9 : w;
}

bool sampler_draw_weighted(const InfoState *is, Rng *rng, int pool, double sigma, RoundState *out, SamplerStats *st) {
    if (pool <= 1) return sampler_draw(is, rng, out, st);
    enum { MAXPOOL = 32 };
    if (pool > MAXPOOL) pool = MAXPOOL;
    RoundState cand[MAXPOOL];
    double w[MAXPOOL], tot = 0;
    for (int i = 0; i < pool; i++) {
        if (!sampler_draw(is, rng, &cand[i], st)) return false;
        w[i] = sampler_bid_weight(is, &cand[i], sigma);
        tot += w[i];
    }
    double r = rng_double(rng) * tot;
    int pick = pool - 1;
    for (int i = 0; i < pool; i++) {
        if (r < w[i]) { pick = i; break; }
        r -= w[i];
    }
    *out = cand[pick];
    return true;
}
