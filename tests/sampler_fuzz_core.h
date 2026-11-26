/* Sampler-Fuzz: Runden mit Zufallsbot auf allen Plätzen; nach jedem Ereignis zieht der Sampler aus dem
 * InfoState jedes Spielers eine Welt. Die Wahrheit ist immer eine gültige Lösung, also muss jede Ziehung gelingen;
 * jede Welt muss round_validate bestehen und infostate_consistent_with erfüllen. Benutzt von
 * tests/test_sampler.c. */
#ifndef WIZARD_TESTS_SAMPLER_FUZZ_CORE_H
#define WIZARD_TESTS_SAMPLER_FUZZ_CORE_H

#include "bots/sampler.h"
#include "fuzz_core.h"

typedef struct {
    uint64_t rounds, worlds, differs;   /* differs: Welten, die von der Wahrheit abweichen */
    SamplerStats sampler;
} SamplerFuzzStats;

/* Eine Runde. 0 = ok. */
static inline int samplerfuzz_round(uint64_t round_seed, SamplerFuzzStats *st, FILE *out) {
    Rng rng, srng;
    rng_seed(&rng, round_seed);
    rng_seed(&srng, round_seed ^ 0x5A5A5A5A12345678ULL);
    RuleConfig cfg;
    int round, dealer;
    fuzz_config(&rng, &cfg, &round, &dealer);
    RoundState s;
    if (round_init(&s, &cfg, round, dealer, &rng) != SETUP_OK) { fprintf(out, "SAMPLERFUZZ: round_init\n"); return 1; }
    InfoState info[MAX_PLAYERS];
    for (int p = 0; p < cfg.players; p++)
        if (!infostate_from_round(&info[p], &s, p)) { fprintf(out, "SAMPLERFUZZ: infostate_from_round\n"); return 1; }
    const char *err = NULL;
    for (;;) {
        for (int p = 0; p < cfg.players && !err; p++) {
            RoundState w;
            if (!sampler_draw(&info[p], &srng, &w, st ? &st->sampler : NULL)) { err = "Ziehung ohne Lösung"; break; }
            if (!round_is_over(&s) && s.phase == PHASE_JUGGLER_PASS) w.current = s.current; /* Welt gehört dem Betrachter */
            err = round_validate(&w);
            if (!err && !infostate_consistent_with(&info[p], &w)) err = "Welt verträgt sich nicht mit dem InfoState";
            if (!err && st) {
                st->worlds++;
                for (int q = 0; q < cfg.players; q++)
                    if (w.hands[q] != s.hands[q]) { st->differs++; break; }
            }
            if (err) fprintf(out, "  Spieler %d, Phase %s\n", p + 1, phase_name(s.phase));
        }
        if (err || round_is_over(&s)) break;
        Action a = random_policy(&s, &rng);
        RoundEvent ev;
        round_apply_ev(&s, a, &ev);
        for (int p = 0; p < cfg.players; p++) {
            RoundEvent view;
            event_view_for(&ev, p, &view);
            if (!infostate_observe(&info[p], &view)) { err = "InfoState lehnt ein wahres Ereignis ab"; break; }
        }
    }
    if (err) {
        fprintf(out, "SAMPLERFUZZ-FEHLER: %s\n  Runden-Seed %" PRIu64 " (nachspielen: ./build/release/tests/fuzz 1 %" PRIu64 " sampler)\n", err,
                round_seed, round_seed);
        round_print(&s, out);
        return 1;
    }
    if (st) st->rounds++;
    return 0;
}

static inline int samplerfuzz_run(uint64_t rounds, uint64_t seed, int threads, FILE *out, SamplerFuzzStats *total) {
    memset(total, 0, sizeof *total);
    volatile int failed = 0;
#ifdef _OPENMP
#pragma omp parallel num_threads(threads)
#endif
    {
        SamplerFuzzStats local;
        memset(&local, 0, sizeof local);
#ifdef _OPENMP
#pragma omp for schedule(static)
#endif
        for (int64_t i = 0; i < (int64_t)rounds; i++) {
            if (failed) continue;
            if (samplerfuzz_round(fuzz_round_seed(seed, (uint64_t)i), &local, out)) failed = 1;
        }
#ifdef _OPENMP
#pragma omp critical
#endif
        {
            total->rounds += local.rounds;
            total->worlds += local.worlds;
            total->differs += local.differs;
            sampler_stats_add(&total->sampler, &local.sampler);
        }
    }
    (void)threads;
    return failed;
}

#endif
