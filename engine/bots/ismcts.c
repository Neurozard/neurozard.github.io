#define _POSIX_C_SOURCE 200809L
#include "bots/ismcts.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core/omp_shim.h"

#include "bots/heuristic.h"

enum { TREES = 8, UCB_BLOCK = 64 };

typedef struct {
    int32_t parent, child, sibling;
    Action action;      /* Kante vom Elternknoten */
    uint8_t actor;      /* wer die Aktion gewählt hat */
    int32_t visits, avail;
    double sum, sumsq;  /* Rundenpunkte des Handelnden */
} Node;

typedef struct {
    Node *node;
    int n, cap;
    Rng rng;
    SamplerStats st;
    uint64_t iter;
    bool ok;
} Tree;

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int new_node(Tree *t, int parent, Action a, int actor) {
    if (t->n == t->cap) {
        int nc = t->cap ? t->cap * 2 : 256;
        Node *nn = realloc(t->node, (size_t)nc * sizeof *nn);
        if (!nn) { t->ok = false; return -1; }
        t->node = nn;
        t->cap = nc;
    }
    Node *nd = &t->node[t->n];
    memset(nd, 0, sizeof *nd);
    nd->parent = parent;
    nd->child = nd->sibling = -1;
    nd->action = a;
    nd->actor = (uint8_t)actor;
    int id = t->n++;
    nd->sibling = t->node[parent].child;   /* an den Anfang der Geschwisterliste */
    t->node[parent].child = id;
    return id;
}

static int find_child(const Tree *t, int node, Action a) {
    for (int c = t->node[node].child; c >= 0; c = t->node[c].sibling)
        if (action_equal(t->node[c].action, a)) return c;
    return -1;
}

static void run_iteration(Tree *t, const InfoState *is, const SearchParams *P, double cexp) {
    RoundState w;
    if (!sampler_draw(is, &t->rng, &w, &t->st)) return;
    int n = w.cfg.players;
    int path[256], plen = 0;
    int cur = 0;
    path[plen++] = 0;
    double lo = -10.0 * w.round, span = 20.0 + 20.0 * w.round;   /* Punktebereich einer Runde, für die UCB-Normierung */
    for (;;) {
        if (round_is_over(&w) || w.phase == PHASE_JUGGLER_PASS) break;
        Action legal[MAX_LEGAL_ACTIONS];
        int nl = round_legal_actions(&w, legal);
        if (nl <= 0) break;
        /* Verfügbarkeit: jede in dieser Welt legale Aktion mit Kind zählt als „möglich gewesen“. */
        int unexpanded[MAX_LEGAL_ACTIONS], nun = 0;
        int kid[MAX_LEGAL_ACTIONS];
        for (int i = 0; i < nl; i++) {
            kid[i] = find_child(t, cur, legal[i]);
            if (kid[i] < 0) unexpanded[nun++] = i;
            else t->node[kid[i]].avail++;
        }
        int pick;
        bool expanded = false;
        if (nun > 0) {
            pick = unexpanded[nun == 1 ? 0 : (int)rng_below(&t->rng, (uint64_t)nun)];
            kid[pick] = new_node(t, cur, legal[pick], w.current);
            if (kid[pick] < 0) return;
            t->node[kid[pick]].avail = 1;
            expanded = true;
        } else {
            double best = -1e300;
            pick = 0;
            for (int i = 0; i < nl; i++) {
                const Node *c = &t->node[kid[i]];
                double mean = (c->sum / c->visits - lo) / span;
                double u = mean + cexp * sqrt(log((double)c->avail) / (double)c->visits);
                if (u > best) { best = u; pick = i; }
            }
        }
        round_apply(&w, legal[pick]);
        cur = kid[pick];
        if (plen < 256) path[plen++] = cur;
        if (expanded) break;
    }
    while (!round_is_over(&w)) {
        Action a;
        if (P->rollout_eps > 0 && rng_double(&t->rng) < P->rollout_eps) {
            Action legal[MAX_LEGAL_ACTIONS];
            int nl = round_legal_actions(&w, legal);
            a = legal[nl <= 1 ? 0 : (int)rng_below(&t->rng, (uint64_t)nl)];
        } else {
            a = heuristic_choose_truth_ex(NULL, &w, P->realistic_bids);
        }
        round_apply(&w, a);
    }
    int sc[MAX_PLAYERS];
    round_scores(&w, sc);
    double others = 0;
    if (P->objective == SEARCH_RELATIVE)
        for (int p = 0; p < n; p++) if (p != is->me) others += sc[p];
    for (int i = 0; i < plen; i++) {
        Node *nd = &t->node[path[i]];
        nd->visits++;
        if (i == 0) continue;   /* die Wurzel hat keinen Handelnden */
        double x = sc[nd->actor];
        if (P->objective == SEARCH_RELATIVE) {
            double o = 0;
            for (int p = 0; p < n; p++) if (p != nd->actor) o += sc[p];
            x -= o / (n - 1);
        }
        nd->sum += x;
        nd->sumsq += x * x;
    }
    (void)others;
}

bool ismcts_decide(const SearchParams *P, const InfoState *is_in, SearchResult *res) {
    InfoState v = *is_in;
    if (v.phase == PHASE_JUGGLER_PASS) return search_decide(P, &v, res);   /* verdeckte Wahlen: PIMC */
    Action legal[MAX_LEGAL_ACTIONS];
    int nl = infostate_legal_own_actions(&v, legal);
    if (nl <= 0) return false;
    if (nl == 1) return search_decide(P, &v, res);   /* trivial */
    memset(res, 0, sizeof *res);
    res->n = nl;
    res->has_tricks = false;
    for (int a = 0; a < nl; a++) res->act[a].action = legal[a];
    double t0 = now_ms();

    int threads = P->threads;
#ifdef _OPENMP
    if (threads <= 0) threads = omp_get_max_threads();
#else
    threads = 1;
#endif
    if (threads < 1) threads = 1;
    bool timed = P->samples <= 0;
    long total = timed ? 0 : (long)P->samples * nl;
    int ntrees = TREES;
    if (!timed && total < ntrees * 8) ntrees = (int)(total / 8) > 0 ? (int)(total / 8) : 1;
    Tree tree[TREES];
    memset(tree, 0, sizeof tree);
    uint64_t seed = P->seed ? P->seed : 0x15C75ULL;
    for (int k = 0; k < ntrees; k++) {
        uint64_t x = seed + 0x9E3779B97F4A7C15ULL * (uint64_t)(k + 1);
        rng_seed(&tree[k].rng, splitmix64_next(&x));
        tree[k].ok = true;
        tree[k].cap = 0;
        tree[k].node = NULL;
        Action none = {ACT_NONE, CARD_NONE, 0};
        /* Wurzel anlegen (Elternindex 0 wird nur beim ersten Knoten gebraucht) */
        tree[k].cap = 256;
        tree[k].node = calloc((size_t)tree[k].cap, sizeof(Node));
        if (!tree[k].node) { for (int j = 0; j < k; j++) free(tree[j].node); return false; }
        tree[k].node[0].parent = -1;
        tree[k].node[0].child = tree[k].node[0].sibling = -1;
        tree[k].node[0].action = none;
        tree[k].n = 1;
    }
    double cexp = 0.7;
    long done_per_tree = 0, target_per_tree = timed ? 0 : (total + ntrees - 1) / ntrees;
    long maxit = (long)(P->max_samples > 0 ? P->max_samples : 100000) * nl / ntrees + 1;
    for (;;) {
        long block = timed ? UCB_BLOCK : target_per_tree - done_per_tree;
        if (block <= 0) break;
        if (timed && done_per_tree >= (long)P->min_samples * nl / ntrees && now_ms() - t0 >= P->time_ms) break;
        if (timed && done_per_tree >= maxit) break;
#ifdef _OPENMP
#pragma omp parallel for num_threads(threads) schedule(dynamic, 1)
#endif
        for (int k = 0; k < ntrees; k++)
            for (long i = 0; i < block; i++) run_iteration(&tree[k], &v, P, cexp);
        done_per_tree += block;
    }
    /* Wurzelstatistik aller Bäume addieren. */
    double sum[MAX_LEGAL_ACTIONS] = {0}, sumsq[MAX_LEGAL_ACTIONS] = {0};
    long visits[MAX_LEGAL_ACTIONS] = {0};
    for (int k = 0; k < ntrees; k++) {
        sampler_stats_add(&res->sampler, &tree[k].st);
        for (int c = tree[k].node[0].child; c >= 0; c = tree[k].node[c].sibling) {
            for (int a = 0; a < nl; a++)
                if (action_equal(legal[a], tree[k].node[c].action)) {
                    visits[a] += tree[k].node[c].visits;
                    sum[a] += tree[k].node[c].sum;
                    sumsq[a] += tree[k].node[c].sumsq;
                }
        }
        res->worlds += tree[k].node[0].visits;
        free(tree[k].node);
    }
    double score[MAX_LEGAL_ACTIONS];
    for (int a = 0; a < nl; a++) {
        SearchActionStat *st = &res->act[a];
        st->worlds = (int)visits[a];
        if (visits[a] > 0) {
            st->mean = sum[a] / (double)visits[a];
            double var = visits[a] > 1 ? (sumsq[a] - sum[a] * sum[a] / (double)visits[a]) / (double)(visits[a] - 1) : 0;
            st->se = var > 0 ? sqrt(var / (double)visits[a]) : 0;
        }
        score[a] = (double)visits[a] + 1e-9 * st->mean;   /* meistbesucht, Gleichstand: bester Mittelwert */
    }
    for (int i = 0; i < nl; i++) res->rank[i] = i;
    for (int i = 1; i < nl; i++) {
        int k = res->rank[i], j = i - 1;
        while (j >= 0 && score[res->rank[j]] < score[k]) { res->rank[j + 1] = res->rank[j]; j--; }
        res->rank[j + 1] = k;
    }
    res->best = res->rank[0];
    res->seconds = (now_ms() - t0) / 1000.0;
    return true;
}
