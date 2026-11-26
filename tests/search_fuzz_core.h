/* Such-Fuzz: Zufallsrunden, in denen die Such-Engine an vielen Entscheidungen aller Spieler befragt wird.
 * Geprüft: Die Antwort ist legal (round_is_legal im echten Zustand) und deckt genau die legalen Aktionen des InfoState ab,
 * die Mittelwerte sind endlich, bei Ansagen summiert sich die Stichverteilung auf 1, die Welten lassen sich immer ziehen.
 * Alle acht Entscheidungsarten (R-31) müssen vorkommen. Benutzt von tests/test_search.c
 * und tests/test_wertnetz.c. */
#ifndef WIZARD_TESTS_SEARCH_FUZZ_CORE_H
#define WIZARD_TESTS_SEARCH_FUZZ_CORE_H

#include <math.h>

#include "bots/search.h"
#include "fuzz_core.h"

/* Wertnetz: gesetzt, dann sucht jede Entscheidung mit diesem Wertnetz (wert_k zufällig 0–2, wert_rest 1) und wird
 * zusätzlich mit 4 Threads wiederholt (bitgleich). */
static const struct WertModel *g_searchfuzz_wert;

typedef struct {
    uint64_t rounds, decisions, forced;
    uint64_t kind[8];   /* 0 Ansage, 1 Karte, 2 Trumpf (Geber), 3 Jongleur/Wolke, 4 Gestaltwandler, 5 Trumpf (Werwolf), 6 Weitergabe, 7 Wolke ±1 */
    uint64_t sampler_failures;
} SearchFuzzStats;

static const char *const SEARCHFUZZ_KINDS[8] = {"Ansage", "Karte", "Trumpf (Geber)", "Jongleur/Wolke-Farbe", "Gestaltwandler-Seite",
                                                "Trumpf (Werwolf)", "Weitergabe", "Wolke ±1"};

/* Eine Runde mit höchstens `max_round` Karten je Spieler; `samples` Welten je Suche; `play_pct` Prozent der Karten-/Ansage-
 * Entscheidungen werden durchsucht (die seltenen Entscheidungsarten immer). 0 = ok. */
static inline int searchfuzz_round(uint64_t round_seed, int samples, int max_round, int play_pct, SearchFuzzStats *st, FILE *out) {
    Rng rng, crng;
    rng_seed(&rng, round_seed);
    rng_seed(&crng, round_seed ^ 0x77AA55CC33DD11EEULL);
    RuleConfig cfg;
    int round, dealer;
    fuzz_config(&rng, &cfg, &round, &dealer);
    int cap = rounds_for_players(cfg.players);
    if (max_round < cap) cap = max_round;
    round = 1 + (int)rng_below(&rng, (uint64_t)cap);
    RoundState s;
    if (round_init(&s, &cfg, round, dealer, &rng) != SETUP_OK) { fprintf(out, "SEARCHFUZZ: round_init\n"); return 1; }
    InfoState info[MAX_PLAYERS];
    for (int p = 0; p < cfg.players; p++)
        if (!infostate_from_round(&info[p], &s, p)) { fprintf(out, "SEARCHFUZZ: infostate_from_round\n"); return 1; }
    const char *err = NULL;
    SearchResult *res = malloc(sizeof *res);
    if (!res) return 1;
    while (!round_is_over(&s) && !err) {
        int cur = s.current;
        Action legal[MAX_LEGAL_ACTIONS];
        int nl = round_legal_actions(&s, legal);
        bool rare = s.phase != PHASE_BIDDING && s.phase != PHASE_PLAY;
        bool special_play = false;
        for (int i = 0; i < nl && s.phase == PHASE_PLAY; i++)
            if (legal[i].card == CARD_JUGGLER || legal[i].card == CARD_CLOUD || legal[i].card == CARD_SHAPESHIFTER) special_play = true;
        if (nl > 1 && (rare || special_play || (int)rng_below(&crng, 100) < play_pct)) {
            SearchParams P = search_params_default();
            P.samples = samples;
            P.threads = 1;
            P.seed = round_seed | 1;
            if (rng_below(&crng, 4) == 0) P.objective = SEARCH_RELATIVE;
            if (rng_below(&crng, 5) == 0) P.weight_bids = true;
            if (rng_below(&crng, 3) == 0) P.rollout_eps = 0.1;
            if (g_searchfuzz_wert) {
                P.wert_model = g_searchfuzz_wert;
                P.wert_k = (int)rng_below(&crng, 3);
                P.wert_rest = 1;
                P.wert_phases = rng_below(&crng, 3) == 0 ? SEARCH_PHASE_PLAY : SEARCH_PHASE_ALL;
            }
            if (!search_decide(&P, &info[cur], res)) err = "search_decide liefert keine Entscheidung";
            else if (g_searchfuzz_wert) {
                SearchParams P4 = P;
                P4.threads = 4;
                SearchResult *r4 = malloc(sizeof *r4);
                if (!r4 || !search_decide(&P4, &info[cur], r4)) err = "search_decide (4 Threads) liefert keine Entscheidung";
                else {
                    if (r4->best != res->best || r4->worlds != res->worlds) err = "Wertnetz-Suche hängt von der Threadzahl ab";
                    for (int i = 0; !err && i < res->n; i++)
                        if (r4->act[i].mean != res->act[i].mean || r4->act[i].se != res->act[i].se || r4->act[i].tricks[0] != res->act[i].tricks[0])
                            err = "Wertnetz-Suche hängt von der Threadzahl ab (Mittelwerte)";
                }
                free(r4);
            }
            if (!err) {
                if (res->n != nl) err = "Zahl der Aktionen weicht ab";
                for (int i = 0; !err && i < res->n; i++) {
                    if (!action_equal(res->act[i].action, legal[i])) err = "Aktionsliste weicht ab";
                    else if (!isfinite(res->act[i].mean) || !isfinite(res->act[i].se)) err = "Mittelwert nicht endlich";
                    else if (res->act[i].worlds <= 0) err = "Aktion ohne Welt bewertet";
                }
                if (!err && (res->best < 0 || res->best >= res->n)) err = "best außerhalb";
                if (!err && !round_is_legal(&s, res->act[res->best].action)) err = "Such-Engine wählt eine illegale Aktion";
                if (!err && res->worlds != samples) err = "nicht alle Welten ziehbar";
                if (!err && res->has_tricks) {
                    for (int i = 0; i < res->n && !err; i++) {
                        double sum = 0;
                        for (int k = 0; k <= s.round; k++) sum += res->act[i].tricks[k];
                        if (fabs(sum - 1.0) > 1e-3) err = "Stichverteilung summiert sich nicht auf 1";
                    }
                }
                if (!err && st) {
                    st->decisions++;
                    st->sampler_failures += res->sampler.failures;
                    int k = -1;
                    if (s.phase == PHASE_BIDDING) k = 0;
                    else if (s.phase == PHASE_TRUMP_CHOICE) k = 2;
                    else if (s.phase == PHASE_WEREWOLF_CHOICE) k = 5;
                    else if (s.phase == PHASE_JUGGLER_PASS) k = 6;
                    else if (s.phase == PHASE_CLOUD_ADJUST) k = 7;
                    if (k >= 0) st->kind[k]++;
                    if (s.phase == PHASE_PLAY) {
                        st->kind[1]++;
                        for (int i = 0; i < nl; i++) {
                            if (legal[i].card == CARD_JUGGLER || legal[i].card == CARD_CLOUD) { st->kind[3]++; break; }
                        }
                        for (int i = 0; i < nl; i++) {
                            if (legal[i].card == CARD_SHAPESHIFTER) { st->kind[4]++; break; }
                        }
                    }
                }
            }
            if (err) {
                fprintf(out, "  Spieler %d, Phase %s, %d Aktionen\n", cur + 1, phase_name(s.phase), nl);
                break;
            }
        } else if (st && nl == 1) {
            st->forced++;
        }
        Action a = legal[nl == 1 ? 0 : (int)rng_below(&rng, (uint64_t)nl)];
        RoundEvent ev;
        round_apply_ev(&s, a, &ev);
        for (int p = 0; p < cfg.players; p++) {
            RoundEvent view;
            event_view_for(&ev, p, &view);
            if (!infostate_observe(&info[p], &view)) { err = "InfoState lehnt ein wahres Ereignis ab"; break; }
        }
    }
    free(res);
    if (err) {
        fprintf(out, "SEARCHFUZZ-FEHLER: %s\n  Runden-Seed %" PRIu64 " (nachspielen: ./build/release/tests/fuzz 1 %" PRIu64 " search)\n", err,
                round_seed, round_seed);
        round_print(&s, out);
        return 1;
    }
    if (st) st->rounds++;
    return 0;
}

static inline int searchfuzz_run(uint64_t rounds, uint64_t seed, int samples, int max_round, int play_pct, int threads, FILE *out,
                                 SearchFuzzStats *total) {
    memset(total, 0, sizeof *total);
    volatile int failed = 0;
#ifdef _OPENMP
#pragma omp parallel num_threads(threads)
#endif
    {
        SearchFuzzStats local;
        memset(&local, 0, sizeof local);
#ifdef _OPENMP
#pragma omp for schedule(dynamic, 4)
#endif
        for (int64_t i = 0; i < (int64_t)rounds; i++) {
            if (failed) continue;
            if (searchfuzz_round(fuzz_round_seed(seed, (uint64_t)i), samples, max_round, play_pct, &local, out)) failed = 1;
        }
#ifdef _OPENMP
#pragma omp critical
#endif
        {
            total->rounds += local.rounds;
            total->decisions += local.decisions;
            total->forced += local.forced;
            total->sampler_failures += local.sampler_failures;
            for (int k = 0; k < 8; k++) total->kind[k] += local.kind[k];
        }
    }
    (void)threads;
    return failed;
}

#endif
