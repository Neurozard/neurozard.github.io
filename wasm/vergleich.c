/* Vergleich nativ gegen WebAssembly: dasselbe Programm läuft nativ und unter Node (build/wasm/vergleich-*.js); die Ausgaben werden
 * mit diff verglichen (wasm/vergleich.sh).
 *
 *   vergleich partien <bot> <spieler> <anzahl> <seed>     je Partie ein SHA-256 über alle Aktionen und Punkte
 *   vergleich entscheidungen <bot> <anzahl> <seed>        feste Entscheidungspunkte (aus Heuristik-Partien, 3–6 Spieler): je Punkt
 *                                                         die gewählte Aktion des Bots, dazu Abstand der zwei besten Policy-Werte
 *   vergleich golden <runden>                             16 Hashes wie der native Golden-Test (4 Bots × 3–6 Spieler)
 *   vergleich messen <bot> <anzahl> <seed>                Rechenzeit je Entscheidung: Median, p95, Mittel (ms)
 *   vergleich welten <ms> <anzahl> <seed>                 Stufe schwer mit Zeitbudget <ms>: gerechnete Welten je Entscheidung (jeder
 *                                                         25. Entscheidungspunkt, damit alle Rundengrößen vorkommen)
 *
 *   vergleich eile <ms> <anzahl> <seed> <n1,n2,…>        Stufe schwer, 1 Thread: volle Bedenkzeit <ms> gegen „beeilen“ sofort nach dem
 *                                                         Start mit Untergrenze n Welten; je n gleiche Wahl, Verlust in Punkten nach
 *                                                         den Mittelwerten der vollen Suche, Rechenzeit nach dem Beeilen (jeder 25.
 *                                                         Entscheidungspunkt)
 *
 *   vergleich staerke <ms> <modus> <seed> <anzahl>       4 Spieler, Stufe schwer mit Zeitbudget <ms> und 1 Thread auf allen Sitzen; je
 *                                                         Seed zwei Partien: erst die geraden, dann die ungeraden Sitze in Scheiben
 *                                                         (25 ms; <modus> „scheiben“) bzw. in Scheiben mit beeilen gleich nach dem
 *                                                         Start (<modus> „eile“). Je Partie eine Zeile: Seed, Verteilung, Punkte
 *
 * <bot>: Stufe oder Bot-Angabe wie in api_new_game; Modelle aus models/gen007.wznn und models/wert006.wznn (Policy-Prior k = 4,
 * Masse 0,9 und Wertnetz wie gegen Menschen). */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bots/bot.h"
#include "bots/netmodel.h"
#include "bots/wertmodel.h"
#include "core/sha256.h"
#include "core/sim.h"

static BotModels g_models;

static uint8_t *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = n > 0 ? malloc((size_t)n) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *len = (size_t)n;
    return b;
}

static bool load_models(void) {
    size_t pl, wl;
    uint8_t *p = slurp("models/gen007.wznn", &pl), *w = slurp("models/wert006.wznn", &wl);
    char err[300];
    if (!p || !w) { fprintf(stderr, "Modelle fehlen (models/gen007.wznn, models/wert006.wznn).\n"); return false; }
    g_models.policy = netmodel_from_mem(p, pl, "gen007", err, sizeof err);
    g_models.wert = wertmodel_from_mem(w, wl, "wert006", err, sizeof err);
    free(p);
    free(w);
    if (!g_models.policy || !g_models.wert) { fprintf(stderr, "%s\n", err); return false; }
    return true;
}

static const char *level_spec(const char *s) {
    if (!strcmp(s, "leicht")) return "heuristik";
    if (!strcmp(s, "mittel")) return "netz";
    if (!strcmp(s, "schwer")) return "such:zeit=500ms";
    return s;
}

static bool make_bot(const char *spec, BotUse use, SeatBot *b) {
    char err[300];
    if (bot_create_with(level_spec(spec), use, &g_models, b, err, sizeof err)) return true;
    fprintf(stderr, "%s\n", err);
    return false;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static void feed_i32(Sha256 *h, int32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    sha256_update(h, b, 4);
}

static void seat_rngs(uint64_t seed, int players, Rng *rng) {
    for (int p = 0; p < players; p++) {
        uint64_t x = seed ^ (0xA24BAED4963EE407ULL * (uint64_t)(p + 1));
        rng_seed(&rng[p], splitmix64_next(&x));
    }
}

/* Spielt eine Partie (alle Plätze derselbe Bot) bis zum Ende oder `max_rounds` Runden; Hash wie im Golden-Test. */
static int play(SeatBot *seats, int players, uint64_t seed, int max_rounds, Sha256 *h) {
    static Sim sim;
    Rng rng[MAX_PLAYERS];
    seat_rngs(seed, players, rng);
    RuleConfig cfg = rule_config_default(players);
    uint64_t fd = seed;
    sim_init(&sim, &cfg, (int)(splitmix64_next(&fd) % (uint64_t)players), seed, (1u << players) - 1);
    int rounds = 0;
    while (!game_is_over(&sim.g) && rounds < max_rounds) {
        if (!sim_start_round(&sim)) return -1;
        while (!round_is_over(&sim.r)) {
            int p = sim.r.current;
            Action a = seatbot_choose(&seats[p], &sim.r, &sim.info[p], &rng[p]);
            if (!round_is_legal(&sim.r, a)) return -1;
            uint8_t rec[4] = {(uint8_t)p, a.type, a.card, (uint8_t)a.arg};
            sha256_update(h, rec, sizeof rec);
            if (!sim_step(&sim, a, NULL)) return -1;
        }
        sim_finish_round(&sim);
        for (int p = 0; p < players; p++) feed_i32(h, sim.g.points[p]);
        rounds++;
    }
    return rounds;
}

static void hex_of(Sha256 *h, char hex[65]) {
    uint8_t d[32];
    sha256_final(h, d);
    sha256_hex(d, hex);
}

static int cmd_partien(const char *spec, int players, int games, uint64_t seed) {
    SeatBot seats[MAX_PLAYERS];
    for (int p = 0; p < players; p++)
        if (!make_bot(spec, BOT_FOR_SOLO, &seats[p])) return 2;
    for (int i = 0; i < games; i++) {
        Sha256 h;
        sha256_init(&h);
        if (play(seats, players, seed + (uint64_t)i, 1000, &h) < 0) { printf("partie %d: FEHLER\n", i); return 1; }
        char hex[65];
        hex_of(&h, hex);
        printf("partie %d %s\n", i, hex);
    }
    return 0;
}

/* Ruft `visit` für jeden Entscheidungspunkt mit mindestens zwei legalen Aktionen aus Heuristik-Partien auf (3–6 Spieler im Wechsel),
 * bis `count` Punkte erreicht sind. */
typedef void (*Visit)(int idx, const RoundState *truth, const InfoState *is, void *ctx);

static void decision_points(int count, uint64_t seed, Visit visit, void *ctx) {
    SeatBot heu;
    make_bot("heuristik", BOT_FOR_SOLO, &heu);
    static Sim sim;
    int idx = 0;
    for (uint64_t game = 0; idx < count; game++) {
        int players = 3 + (int)(game % 4);
        uint64_t s = seed + game;
        Rng rng[MAX_PLAYERS];
        seat_rngs(s, players, rng);
        RuleConfig cfg = rule_config_default(players);
        uint64_t fd = s;
        sim_init(&sim, &cfg, (int)(splitmix64_next(&fd) % (uint64_t)players), s, (1u << players) - 1);
        while (!game_is_over(&sim.g) && idx < count) {
            sim_start_round(&sim);
            while (!round_is_over(&sim.r)) {
                int p = sim.r.current;
                Action legal[MAX_LEGAL_ACTIONS];
                if (idx < count && infostate_legal_own_actions(&sim.info[p], legal) >= 2) visit(idx++, &sim.r, &sim.info[p], ctx);
                Action a = seatbot_choose(&heu, &sim.r, &sim.info[p], &rng[p]);
                sim_step(&sim, a, NULL);
            }
            sim_finish_round(&sim);
        }
    }
}

typedef struct {
    SeatBot bot;
    uint64_t seed;
    double *ms;
    bool policy_margin;
} PointCtx;

static void decide_point(int idx, const RoundState *truth, const InfoState *is, void *vctx) {
    PointCtx *c = vctx;
    Rng rng;
    rng_seed(&rng, c->seed ^ (0x9E3779B97F4A7C15ULL * (uint64_t)(idx + 1)));
    double t0 = now_ms();
    Action a = seatbot_choose(&c->bot, truth, is, &rng);
    double dt = now_ms() - t0;
    if (c->ms) { c->ms[idx] = dt; return; }
    printf("%d %d", idx, action_to_index(action_canonical(a)));
    if (c->policy_margin) {   /* Abstand der zwei besten Policy-Werte: zeigt, ob eine Abweichung ein Beinahe-Gleichstand ist */
        Action legal[MAX_LEGAL_ACTIONS];
        float pr[MAX_LEGAL_ACTIONS];
        int n = infostate_legal_own_actions(is, legal);
        if (netmodel_policy(g_models.policy, is, legal, n, pr, NULL)) {
            float b1 = -1, b2 = -1;
            for (int i = 0; i < n; i++) {
                if (pr[i] > b1) { b2 = b1; b1 = pr[i]; }
                else if (pr[i] > b2) b2 = pr[i];
            }
            printf(" %.3g", (double)(b1 - b2));
        }
    }
    printf("\n");
}

static int cmd_points(const char *spec, int count, uint64_t seed, bool measure) {
    static PointCtx c;
    if (!make_bot(spec, BOT_FOR_SOLO, &c.bot)) return 2;
    c.seed = seed;
    c.policy_margin = !strcmp(c.bot.bot.name, "netz");
    c.ms = measure ? calloc((size_t)count, sizeof *c.ms) : NULL;
    decision_points(count, seed, decide_point, &c);
    if (!measure) return 0;
    double sum = 0;
    for (int i = 0; i < count; i++) sum += c.ms[i];
    for (int i = 1; i < count; i++) /* Einfügesortierung genügt für einige tausend Werte */
        for (int k = i; k > 0 && c.ms[k] < c.ms[k - 1]; k--) { double t = c.ms[k]; c.ms[k] = c.ms[k - 1]; c.ms[k - 1] = t; }
    printf("%s: %d Entscheidungen, Median %.3f ms, p95 %.3f ms, Mittel %.3f ms\n", spec, count, c.ms[count / 2], c.ms[count * 95 / 100],
           sum / count);
    free(c.ms);
    return 0;
}

typedef struct {
    SearchParams sp;
    int *worlds;
} WorldsCtx;

enum { WORLDS_STRIDE = 25 };

static void count_worlds(int idx, const RoundState *truth, const InfoState *is, void *vctx) {
    (void)truth;
    WorldsCtx *c = vctx;
    SearchResult res;
    if (idx % WORLDS_STRIDE) return;
    c->worlds[idx / WORLDS_STRIDE] = search_decide(&c->sp, is, &res) && !res.trivial ? res.worlds : -1;
}

static int cmd_worlds(double ms, int count, uint64_t seed) {
    SeatBot b;
    if (!make_bot("schwer", BOT_FOR_SOLO, &b)) return 2;
    WorldsCtx c = {b.bot.sp, calloc((size_t)count, sizeof(int))};
    c.sp.time_ms = ms;
    c.sp.seed = seed;
    decision_points(count * WORLDS_STRIDE, seed, count_worlds, &c);
    int n = 0;
    for (int i = 0; i < count; i++)
        if (c.worlds[i] >= 0) c.worlds[n++] = c.worlds[i];
    for (int i = 1; i < n; i++)
        for (int k = i; k > 0 && c.worlds[k] < c.worlds[k - 1]; k--) { int t = c.worlds[k]; c.worlds[k] = c.worlds[k - 1]; c.worlds[k - 1] = t; }
    long sum = 0;
    for (int i = 0; i < n; i++) sum += c.worlds[i];
    printf("schwer, %.0f ms: %d Entscheidungen, Welten Median %d, p5 %d, Mittel %.0f\n", ms, n, c.worlds[n / 2], c.worlds[n * 5 / 100],
           (double)sum / n);
    free(c.worlds);
    return 0;
}

enum { HURRY_MAX = 8 };

typedef struct {
    SearchParams sp;
    int nf, floors[HURRY_MAX];
    int points, same[HURRY_MAX];
    double loss[HURRY_MAX], *ms[HURRY_MAX];
} HurryCtx;

static void hurry_point(int idx, const RoundState *truth, const InfoState *is, void *vctx) {
    (void)truth;
    HurryCtx *c = vctx;
    if (idx % WORLDS_STRIDE) return;
    SearchParams full = c->sp;
    full.seed = c->sp.seed ^ (0x9E3779B97F4A7C15ULL * (uint64_t)(idx + 1));
    SearchResult rf, rh;
    if (!search_decide(&full, is, &rf) || rf.trivial) return;
    int k = c->points++;
    for (int f = 0; f < c->nf; f++) {
        SearchParams h = full;
        h.hurry_samples = c->floors[f];
        SearchJob *j = search_begin(&h, is);
        double t0 = now_ms();
        search_hurry(j);
        search_step(j, 0);
        bool ok = search_end(j, &rh);
        c->ms[f][k] = now_ms() - t0;
        if (!ok) continue;
        int a = search_find(&rf, rh.act[rh.best].action);
        if (a == rf.best) c->same[f]++;
        else if (a >= 0 && rf.act[a].worlds > 0) c->loss[f] += rf.act[rf.best].mean - rf.act[a].mean;
    }
}

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static int cmd_hurry(double ms, int count, uint64_t seed, const char *list) {
    SeatBot b;
    if (!make_bot("schwer", BOT_FOR_SOLO, &b)) return 2;
    static HurryCtx c;
    c.sp = b.bot.sp;
    c.sp.time_ms = ms;
    c.sp.threads = 1;
    c.sp.seed = seed;
    for (const char *q = list; *q && c.nf < HURRY_MAX; q++) {
        c.floors[c.nf] = atoi(q);
        c.ms[c.nf] = calloc((size_t)count, sizeof(double));
        c.nf++;
        while (*q && *q != ',') q++;
        if (!*q) break;
    }
    decision_points(count * WORLDS_STRIDE, seed, hurry_point, &c);
    for (int f = 0; f < c.nf; f++) {
        int n = c.points;
        qsort(c.ms[f], (size_t)n, sizeof(double), cmp_double);
        printf("Untergrenze %4d: %d Entscheidungen, gleiche Wahl %.1f %%, Verlust %.3f Punkte je Entscheidung, Rechenzeit nach dem Beeilen "
               "Median %.2f ms, p95 %.2f ms, max %.2f ms\n",
               c.floors[f], n, 100.0 * c.same[f] / n, c.loss[f] / n, c.ms[f][n / 2], c.ms[f][n * 95 / 100], c.ms[f][n - 1]);
    }
    return 0;
}

/* Eine Entscheidung in Scheiben zu 25 ms; `hurry`: gleich nach dem Start beeilen. */
static Action choose_sliced(SeatBot *b, const RoundState *truth, const InfoState *is, Rng *rng, bool hurry) {
    Action a;
    SearchJob *j = seatbot_begin(b, truth, is, rng, &a);
    if (!j) return a;
    if (hurry) search_hurry(j);
    while (!search_step(j, 25)) {}
    return seatbot_end(j, is);
}

static int cmd_strength(double ms, const char *mode, uint64_t seed0, int count) {
    bool hurry = !strcmp(mode, "eile");
    if (!hurry && strcmp(mode, "scheiben")) { fprintf(stderr, "Modus: scheiben oder eile\n"); return 2; }
    enum { P = 4 };
    SeatBot seats[P];
    for (int p = 0; p < P; p++) {
        if (!make_bot("schwer", BOT_FOR_SOLO, &seats[p])) return 2;
        seats[p].bot.sp.time_ms = ms;
        seats[p].bot.sp.threads = 1;
    }
    static Sim sim;
    for (int i = 0; i < count; i++) {
        uint64_t seed = seed0 + (uint64_t)i;
        for (int swap = 0; swap < 2; swap++) {
            Rng rng[MAX_PLAYERS];
            seat_rngs(seed, P, rng);
            RuleConfig cfg = rule_config_default(P);
            uint64_t fd = seed;
            sim_init(&sim, &cfg, (int)(splitmix64_next(&fd) % (uint64_t)P), seed, (1u << P) - 1);
            while (!game_is_over(&sim.g)) {
                if (!sim_start_round(&sim)) return 1;
                while (!round_is_over(&sim.r)) {
                    int p = sim.r.current;
                    bool sliced = (p % 2) == swap;
                    Action a = sliced ? choose_sliced(&seats[p], &sim.r, &sim.info[p], &rng[p], hurry)
                                      : seatbot_choose(&seats[p], &sim.r, &sim.info[p], &rng[p]);
                    if (!round_is_legal(&sim.r, a) || !sim_step(&sim, a, NULL)) return 1;
                }
                sim_finish_round(&sim);
            }
            printf("%llu %d", (unsigned long long)seed, swap);
            for (int p = 0; p < P; p++) printf(" %d", sim.g.points[p]);
            printf("\n");
            fflush(stdout);
        }
    }
    return 0;
}

static int cmd_golden(int rounds) {
    static const char *const LABELS[4] = {"heuristik", "such100", "netz", "such100+wert+prior"};
    static const char *const SPECS[4] = {"heuristik", "such:samples=100", "netz", "such:samples=100"};
    static const BotUse USE[4] = {BOT_FOR_SOLO, BOT_FOR_VERGLEICH, BOT_FOR_SOLO, BOT_FOR_SOLO};
    for (int k = 0; k < 4; k++)
        for (int players = 3; players <= 6; players++) {
            SeatBot seats[MAX_PLAYERS];
            for (int p = 0; p < players; p++)
                if (!make_bot(SPECS[k], USE[k], &seats[p])) return 2;
            Sha256 h;
            sha256_init(&h);
            int done = 0;
            for (uint64_t game = 0; done < rounds; game++) {
                int r = play(seats, players, 500000000ULL + 1000000ULL * (uint64_t)players + game, rounds - done, &h);
                if (r < 0) return 1;
                done += r;
            }
            char hex[65];
            hex_of(&h, hex);
            printf("%s  %s %dp\n", hex, LABELS[k], players);
            fflush(stdout);
        }
    return 0;
}

int main(int argc, char **argv) {
    if (!load_models()) return 2;
    if (argc == 6 && !strcmp(argv[1], "partien")) return cmd_partien(argv[2], atoi(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10));
    if (argc == 5 && !strcmp(argv[1], "entscheidungen")) return cmd_points(argv[2], atoi(argv[3]), strtoull(argv[4], NULL, 10), false);
    if (argc == 5 && !strcmp(argv[1], "messen")) return cmd_points(argv[2], atoi(argv[3]), strtoull(argv[4], NULL, 10), true);
    if (argc == 3 && !strcmp(argv[1], "golden")) return cmd_golden(atoi(argv[2]));
    if (argc == 5 && !strcmp(argv[1], "welten")) return cmd_worlds(atof(argv[2]), atoi(argv[3]), strtoull(argv[4], NULL, 10));
    if (argc == 6 && !strcmp(argv[1], "staerke")) return cmd_strength(atof(argv[2]), argv[3], strtoull(argv[4], NULL, 10), atoi(argv[5]));
    if (argc == 6 && !strcmp(argv[1], "eile")) return cmd_hurry(atof(argv[2]), atoi(argv[3]), strtoull(argv[4], NULL, 10), argv[5]);
    fprintf(stderr, "Verwendung: siehe Kopf von wasm/vergleich.c\n");
    return 2;
}
