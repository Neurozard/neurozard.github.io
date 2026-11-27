/* Netz-Fuzz: Zufallsrunden in zufälligen Regelkonfigurationen; an jedem Entscheidungspunkt entscheidet der Bot `netz` (beste Aktion
 * und gezogen mit Temperatur) und, in einem Teil der Fälle, die Such-Engine mit Policy-Prior (Kandidaten kürzen).
 * Geprüft: jede Aktion ist legal (round_is_legal im echten Zustand), dieselbe Anfrage mit demselben Modell und Zufallsstand ergibt dieselbe
 * Aktion, die Prior-Wahrscheinlichkeiten sind gültig (Summe 1), die gekürzte Kandidatenliste enthält mindestens eine Aktion und die Antwort
 * der Suche gehört zu den im Rennen gebliebenen Kandidaten. Alle acht Entscheidungsarten müssen vorkommen. Benutzt von
 * tests/test_netbot.c. */
#ifndef WIZARD_TESTS_NET_FUZZ_CORE_H
#define WIZARD_TESTS_NET_FUZZ_CORE_H

#include <math.h>

#include "bots/bot.h"
#include "bots/netmodel.h"
#include "bots/search.h"
#include "core/fsutil.h"
#include "features/features.h"
#include "fuzz_core.h"
#include "nn/net.h"

typedef struct {
    uint64_t rounds, net_decisions, prior_searches, pruned, forced;
    uint64_t kind[8];   /* 0 Ansage, 1 Karte, 2 Trumpf (Geber), 3 Jongleur/Wolke, 4 Gestaltwandler, 5 Trumpf (Werwolf), 6 Weitergabe, 7 Wolke ±1 */
} NetFuzzStats;

/* Zufällig initialisiertes kleines Modell (die Güte ist egal, nur die Schnittstelle zählt). */
static inline bool netfuzz_make_model(const char *path, uint64_t seed, const char *arch_text) {
    NetArch a;
    if (!net_arch_parse(&a, FEATURE_DIM, arch_text)) return false;
    Net *n = net_create(&a, seed);
    if (!n) return false;
    n->meta.generation = 7;
    /* Köpfe etwas größer als beim Start, damit die Policy nicht fast gleichverteilt ist */
    for (int l = a.nh; l < n->nlayers; l++) {
        size_t cnt = (size_t)n->layer[l].in * (size_t)n->layer[l].out;
        for (size_t k = 0; k < cnt; k++) n->params[n->layer[l].woff + k] *= 12.0f;
    }
    char err[200];
    bool ok = net_save(n, path, false, err, sizeof err);
    net_free(n);
    return ok;
}

static inline int netfuzz_kind(const RoundState *s, const Action *legal, int nl) {
    if (s->phase == PHASE_BIDDING) return 0;
    if (s->phase == PHASE_TRUMP_CHOICE) return 2;
    if (s->phase == PHASE_WEREWOLF_CHOICE) return 5;
    if (s->phase == PHASE_JUGGLER_PASS) return 6;
    if (s->phase == PHASE_CLOUD_ADJUST) return 7;
    return s->phase == PHASE_PLAY ? 1 : -1;
    (void)legal; (void)nl;
}

static inline int netfuzz_round(uint64_t round_seed, const char *model, int search_pct, NetFuzzStats *st, FILE *out) {
    Rng rng, crng;
    rng_seed(&rng, round_seed);
    rng_seed(&crng, round_seed ^ 0x1234FEDC9876ABCDULL);
    RuleConfig cfg;
    int round, dealer;
    fuzz_config(&rng, &cfg, &round, &dealer);
    RoundState s;
    if (round_init(&s, &cfg, round, dealer, &rng) != SETUP_OK) { fprintf(out, "NETFUZZ: round_init\n"); return 1; }
    InfoState info[MAX_PLAYERS];
    for (int p = 0; p < cfg.players; p++)
        if (!infostate_from_round(&info[p], &s, p)) { fprintf(out, "NETFUZZ: infostate_from_round\n"); return 1; }
    char err_text[300], spec[400];
    SeatBot best, drawn;
    snprintf(spec, sizeof spec, "netz:modell=%s", model);
    if (!bot_create(spec, BOT_FOR_VERGLEICH, &best, err_text, sizeof err_text)) { fprintf(out, "NETFUZZ: %s\n", err_text); return 1; }
    snprintf(spec, sizeof spec, "netz:modell=%s,temp=1", model);
    if (!bot_create(spec, BOT_FOR_VERGLEICH, &drawn, err_text, sizeof err_text)) { fprintf(out, "NETFUZZ: %s\n", err_text); return 1; }
    const NetModel *prior = netmodel_get(model, err_text, sizeof err_text);
    if (!prior) { fprintf(out, "NETFUZZ: %s\n", err_text); return 1; }
    SearchResult *res = malloc(sizeof *res);
    if (!res) return 1;
    const char *err = NULL;
    while (!round_is_over(&s) && !err) {
        int cur = s.current;
        Action legal[MAX_LEGAL_ACTIONS];
        int nl = round_legal_actions(&s, legal);
        int kind = netfuzz_kind(&s, legal, nl);
        if (nl > 1) {
            for (int v = 0; v < 2 && !err; v++) {
                SeatBot *b = v ? &drawn : &best;
                Rng r1, r2;
                uint64_t rs = round_seed + (uint64_t)v * 7 + (uint64_t)nl;
                rng_seed(&r1, rs);
                rng_seed(&r2, rs);
                Action a1 = seatbot_choose(b, &s, &info[cur], &r1), a2 = seatbot_choose(b, &s, &info[cur], &r2);
                if (!round_is_legal(&s, a1)) err = "netz wählt eine illegale Aktion";
                else if (!action_equal(a1, a2)) err = "netz ist bei gleichem Modell und Zufallsstand nicht deterministisch";
                else {   /* die Aktion gehört zur Liste des InfoState */
                    Action il[MAX_LEGAL_ACTIONS];
                    int ni = infostate_legal_own_actions(&info[cur], il);
                    bool found = false;
                    for (int i = 0; i < ni; i++) found |= action_equal(il[i], action_canonical(a1));
                    if (!found) err = "netz wählt eine Aktion außerhalb der legalen Liste des InfoState";
                }
            }
            if (st) {
                st->net_decisions++;
                if (kind >= 0) st->kind[kind]++;
                if (kind == 1)
                    for (int i = 0; i < nl; i++) {
                        if (legal[i].card == CARD_JUGGLER || legal[i].card == CARD_CLOUD) { st->kind[3]++; break; }
                    }
                if (kind == 1)
                    for (int i = 0; i < nl; i++) {
                        if (legal[i].card == CARD_SHAPESHIFTER) { st->kind[4]++; break; }
                    }
            }
            if (!err && (kind != 0 && kind != 1 ? true : (int)rng_below(&crng, 100) < search_pct)) {   /* Suche mit Prior (seltene Arten immer) */
                SearchParams P = search_params_default();
                P.samples = 8 + (int)rng_below(&crng, 9);
                P.threads = 1;
                P.seed = round_seed | 1;
                P.prior_model = prior;
                P.prior_k = rng_below(&crng, 4) == 0 ? SEARCH_PRIOR_ALL : 1 + (int)rng_below(&crng, 5);
                P.prior_mass = (double)rng_below(&crng, 101) / 100.0;
                if (rng_below(&crng, 3) == 0) P.race_z = 0;
                if (!search_decide(&P, &info[cur], res)) err = "search_decide mit Prior liefert keine Entscheidung";
                else {
                    if (res->n != nl) err = "Zahl der Aktionen weicht ab";
                    if (!err && !res->has_prior) err = "Prior hat nicht mitgewirkt";
                    double psum = 0;
                    for (int i = 0; i < res->n && !err; i++) {
                        if (!action_equal(res->act[i].action, legal[i])) err = "Aktionsliste weicht ab";
                        else if (!isfinite(res->act[i].mean) || !isfinite(res->act[i].se)) err = "Mittelwert nicht endlich";
                        else if (!(res->prior_p[i] >= 0.0f)) err = "Prior-Wahrscheinlichkeit negativ";
                        psum += res->prior_p[i];
                    }
                    if (!err && fabs(psum - 1.0) > 1e-3) err = "Prior-Wahrscheinlichkeiten summieren sich nicht auf 1";
                    if (!err && (res->best < 0 || res->best >= res->n)) err = "best außerhalb";
                    if (!err && !round_is_legal(&s, res->act[res->best].action)) err = "Suche mit Prior wählt eine illegale Aktion";
                    if (!err && res->act[res->best].worlds <= 0) err = "die gewählte Aktion wurde in keiner Welt bewertet";
                    int evaluated = 0;
                    for (int i = 0; i < res->n; i++) evaluated += res->act[i].worlds > 0;
                    if (!err && evaluated < 1) err = "gekürzte Kandidatenliste ist leer";
                    if (!err && evaluated + res->excluded < res->n) err = "ausgeschiedene Aktionen werden nicht gezählt";
                    if (st) { st->prior_searches++; st->pruned += (uint64_t)res->excluded; }
                }
            }
        } else if (st) {
            st->forced++;
        }
        Action a = legal[nl == 1 ? 0 : (int)rng_below(&rng, (uint64_t)nl)];
        RoundEvent ev;
        round_apply_ev(&s, a, &ev);
        for (int p = 0; p < cfg.players && !err; p++) {
            RoundEvent view;
            event_view_for(&ev, p, &view);
            if (!infostate_observe(&info[p], &view)) err = "InfoState lehnt ein wahres Ereignis ab";
        }
    }
    free(res);
    if (err) {
        fprintf(out, "NETFUZZ-FEHLER: %s\n  Runden-Seed %" PRIu64 "\n", err, round_seed);
        return 1;
    }
    if (st) st->rounds++;
    return 0;
}

static inline int netfuzz_run(uint64_t rounds, uint64_t seed, const char *model, int search_pct, int threads, FILE *out, NetFuzzStats *total) {
    memset(total, 0, sizeof *total);
    volatile int failed = 0;
#pragma omp parallel num_threads(threads)
    {
        NetFuzzStats local;
        memset(&local, 0, sizeof local);
#pragma omp for schedule(dynamic, 4)
        for (int64_t i = 0; i < (int64_t)rounds; i++) {
            if (failed) continue;
            if (netfuzz_round(fuzz_round_seed(seed, (uint64_t)i), model, search_pct, &local, out)) failed = 1;
        }
#pragma omp critical
        {
            total->rounds += local.rounds;
            total->net_decisions += local.net_decisions;
            total->prior_searches += local.prior_searches;
            total->pruned += local.pruned;
            total->forced += local.forced;
            for (int k = 0; k < 8; k++) total->kind[k] += local.kind[k];
        }
    }
    return failed;
}

#endif
