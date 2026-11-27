/* Bot-Fuzz: komplette Partien mit gemischten Bots, alle Invarianten nach jeder Aktion.
 *
 * Geprüft wird: jede Bot-Aktion ist legal (round_is_legal), round_validate nach jeder Aktion, der InfoState jedes
 * Platzes passt nach jedem Ereignis zur Wahrheit und liefert dieselben legalen Aktionen (fuzz_check_info), die
 * Partie endet mit gültigen Punkten. Konfiguration (Spieleranzahl, Sonderkarten, Schalter) zufällig
 * (e2e_config). Benutzt von tests/test_bots.c. */
#ifndef WIZARD_TESTS_BOT_FUZZ_CORE_H
#define WIZARD_TESTS_BOT_FUZZ_CORE_H

#include "bots/bot.h"
#include "core/sim.h"
#include "fuzz_core.h"

/* Zufällige Regelkonfiguration (3–6 Spieler, alle Schalter) und erster Geber. */
static inline void e2e_config(Rng *rng, RuleConfig *cfg, int *first_dealer) {
    int n = MIN_PLAYERS + (int)rng_below(rng, 4);
    *cfg = rule_config_default(n);
    if (rng_below(rng, 100) >= 85) cfg->special_mask = (uint8_t)rng_below(rng, 128);
    cfg->house_rule = rng_below(rng, 100) < 80;
    cfg->dealer_may_pick_no_trump = rng_below(rng, 100) < 20;
    cfg->cloud_suit_any = rng_below(rng, 100) < 80;
    cfg->cloud_keeps_house_rule = rng_below(rng, 100) < 20;
    cfg->bomb_lead_binds_suit = rng_below(rng, 100) < 20;
    cfg->cloud_before_juggler = rng_below(rng, 100) < 20;
    *first_dealer = (int)rng_below(rng, (uint64_t)n);
}

static inline uint64_t e2e_seed(uint64_t seed, uint64_t i) {
    uint64_t s = seed + i * 0x9E3779B97F4A7C15ULL;
    return splitmix64_next(&s);
}

typedef struct {
    uint64_t games, actions, rounds, oracle_actions, heuristic_actions, random_actions, search_actions;
} BotFuzzStats;

/* Bot-Mischungen: aus diesen Namen wird jeder Platz zufällig besetzt. */
typedef struct {
    const char *label;
    int n;
    const char *bots[3];
} BotMix;

static const BotMix BOTFUZZ_MIXES[] = {
    {"zufall", 1, {"zufall"}},
    {"heuristik", 1, {"heuristik"}},
    {"heuristik+zufall", 2, {"heuristik", "zufall"}},
    {"orakel+heuristik", 2, {"orakel", "heuristik"}},
    {"orakel+zufall", 2, {"orakel", "zufall"}},
    {"orakel+heuristik+zufall", 3, {"orakel", "heuristik", "zufall"}},
    {"such+heuristik+zufall", 3, {"such:samples=6", "heuristik", "zufall"}},   /* langsam: nicht in make test */
};
enum {
    BOTFUZZ_NMIXES = (int)(sizeof BOTFUZZ_MIXES / sizeof BOTFUZZ_MIXES[0]),
    BOTFUZZ_NMIXES_FAST = BOTFUZZ_NMIXES - 1,   /* Mischungen ohne Such-Engine (Debug-Tests) */
};

/* Eine Partie. 0 = ok. */
static inline int botfuzz_one(uint64_t seed, const BotMix *mix, BotFuzzStats *st, FILE *out) {
    Rng rng;
    rng_seed(&rng, seed);
    RuleConfig cfg;
    int dealer;
    e2e_config(&rng, &cfg, &dealer);
    int n = cfg.players;
    SeatBot seats[MAX_PLAYERS];
    Rng brng[MAX_PLAYERS];
    char err[200];
    for (int p = 0; p < n; p++) {
        const char *name = mix->bots[rng_below(&rng, (uint64_t)mix->n)];
        if (!bot_create(name, BOT_FOR_VERGLEICH, &seats[p], err, sizeof err)) {
            fprintf(out, "BOTFUZZ: %s\n", err);
            return 1;
        }
        rng_seed(&brng[p], splitmix64_next(&seed) + (uint64_t)p);
    }
    Sim *sim = malloc(sizeof *sim);
    if (!sim) return 1;
    int rc = 0;
    const char *fail = NULL;
    if (sim_init(sim, &cfg, dealer, seed, (1u << n) - 1) != SETUP_OK) fail = "sim_init";
    while (!fail && !game_is_over(&sim->g)) {
        if (!sim_start_round(sim)) { fail = "sim_start_round"; break; }
        while (!fail && !round_is_over(&sim->r)) {
            int p = sim->r.current;
            Action a = seatbot_choose(&seats[p], &sim->r, &sim->info[p], &brng[p]);
            if (!round_is_legal(&sim->r, a)) {
                fprintf(out, "  Bot „%s“ (Platz %d) wählte Aktion Typ %d Karte %d Arg %d, Phase %s\n", seats[p].bot.name, p + 1,
                        a.type, a.card, a.arg, phase_name(sim->r.phase));
                round_print(&sim->r, out);
                fail = "Bot wählte eine illegale Aktion";
                break;
            }
            if (st) {
                st->actions++;
                if (seats[p].oracle) st->oracle_actions++;
                else if (strcmp(seats[p].bot.name, "heuristik") == 0) st->heuristic_actions++;
                else if (strcmp(seats[p].bot.name, "such") == 0) st->search_actions++;
                else st->random_actions++;
            }
            if (!sim_step(sim, a, NULL)) { fail = "InfoState lehnt ein wahres Ereignis ab"; break; }
            const char *err2 = round_validate(&sim->r);
            if (err2) { fprintf(out, "  %s\n", err2); fail = "round_validate"; break; }
            int bad;
            const char *e3 = fuzz_check_info(sim->info, &sim->r, &bad);
            if (e3) {
                fprintf(out, "  Betroffen: Spieler %d: %s\n", bad, e3);
                infostate_print(&sim->info[bad], out);
                fail = "InfoState passt nicht zur Wahrheit";
            }
        }
        if (fail) break;
        if (st) st->rounds++;
        sim_finish_round(sim);
    }
    if (!fail) {
        for (int p = 0; p < n; p++)
            if (sim->g.points[p] < -10 * 20 * 20 || sim->g.points[p] > 300 * 20) fail = "Punkte außerhalb des möglichen Bereichs";
    }
    if (fail) {
        fprintf(out, "BOTFUZZ-FEHLER (%s): %s\n  Seed %" PRIu64 ", Mischung %s, %d Spieler\n"
                     "  (nachspielen: ./build/release/tests/fuzz 1 %" PRIu64 " bot %d)\n",
                mix->label, fail, seed, mix->label, n, seed, (int)(mix - BOTFUZZ_MIXES));
        rc = 1;
    }
    if (st) st->games++;
    free(sim);
    return rc;
}

/* `games` Partien je Mischung ab Seed. 0 = ok. */
static inline int botfuzz_run(uint64_t games, uint64_t seed, int threads, FILE *out, BotFuzzStats *total, int nmixes) {
    memset(total, 0, sizeof *total);
    volatile int failed = 0;
    for (int m = 0; m < nmixes && !failed; m++) {
#ifdef _OPENMP
#pragma omp parallel num_threads(threads)
#endif
        {
            BotFuzzStats local;
            memset(&local, 0, sizeof local);
#ifdef _OPENMP
#pragma omp for schedule(static)
#endif
            for (int64_t i = 0; i < (int64_t)games; i++) {
                if (failed) continue;
                uint64_t s = e2e_seed(seed + (uint64_t)m * 7919, (uint64_t)i);
                if (botfuzz_one(s, &BOTFUZZ_MIXES[m], &local, out)) failed = 1;
            }
#ifdef _OPENMP
#pragma omp critical
#endif
            {
                total->games += local.games;
                total->actions += local.actions;
                total->rounds += local.rounds;
                total->oracle_actions += local.oracle_actions;
                total->heuristic_actions += local.heuristic_actions;
                total->random_actions += local.random_actions;
                total->search_actions += local.search_actions;
            }
        }
    }
    (void)threads;
    return failed;
}

#endif
