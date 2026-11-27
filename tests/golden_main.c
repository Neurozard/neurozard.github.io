/* Golden-Test (make test-golden): spielt je Spielerzahl 3–6 feste Runden mit vier Bot-Arten und bildet einen SHA-256 über alle Aktionen
 * und Punkte. Das Programm wird nur im Messung-Build (make messung: feste Flags, -march=x86-64-v3, -ffp-contract=off) gebaut; die Hashes
 * gelten nur für dieses Binary (WebAssembly: eigene Hashes unter wasm/golden/).
 *
 *   golden --policy models/gen007.wznn --wert models/wert006.wznn [--datei tests/golden/<name>.sha256] [--threads N] [--runden 200] [--neu]
 *
 * Ohne --neu werden die Hashes mit der Datei verglichen (Exit 0 = gleich, 1 = Abweichung). --neu schreibt die Datei neu.
 * Hashinhalt je (Bot, Spielerzahl): je Aktion (Platz, Typ, Karte, Arg), nach jeder Runde die Gesamtpunkte aller Plätze. Verteil-Seeds
 * ab GOLDEN_SEED_BASE. Eine „Runde“ ist eine Spielrunde; die Partien werden nacheinander gespielt, bis
 * --runden Runden erreicht sind (die letzte Partie bricht dann ab). */
#define _POSIX_C_SOURCE 200809L
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bots/bot.h"
#include "core/rng.h"
#include "core/sha256.h"
#include "core/sim.h"
#include "nn/gemm.h"

#define GOLDEN_SEED_BASE 500000000ULL   /* je Spielerzahl + 10^6·Spieler, je Partie + Index */

static const char *const LABELS[4] = {"heuristik", "such100", "netz", "such100+wert+prior"};

static void bot_spec(int kind, int threads, const char *policy, const char *wert, char *buf, size_t cap) {
    switch (kind) {
    case 0: snprintf(buf, cap, "heuristik"); break;
    case 1: snprintf(buf, cap, "such:samples=100,threads=%d", threads); break;
    case 2: snprintf(buf, cap, "netz:modell=%s", policy); break;
    default: snprintf(buf, cap, "such:samples=100,threads=%d,prior=%s,wert=%s", threads, policy, wert); break;
    }
}

static void feed(Sha256 *h, const void *p, size_t n) { sha256_update(h, p, n); }
static void feed_i32(Sha256 *h, int32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    feed(h, b, 4);
}

/* Spielt `rounds` Runden und liefert den Hash als Hex. */
static bool run_one(int kind, int players, int rounds, int threads, const char *policy, const char *wert, char hex[65], char *err, size_t cap) {
    char spec[700];
    bot_spec(kind, threads, policy, wert, spec, sizeof spec);
    SeatBot seats[MAX_PLAYERS];
    for (int p = 0; p < players; p++)
        if (!bot_create(spec, BOT_FOR_VERGLEICH, &seats[p], err, cap)) return false;
    RuleConfig cfg = rule_config_default(players);
    Sha256 h;
    sha256_init(&h);
    Sim *sim = malloc(sizeof *sim);
    if (!sim) { snprintf(err, cap, "Speicher voll"); return false; }
    int done = 0;
    for (int game = 0; done < rounds; game++) {
        uint64_t deal_seed = GOLDEN_SEED_BASE + 1000000ULL * (uint64_t)players + (uint64_t)game;
        Rng rng[MAX_PLAYERS];
        for (int p = 0; p < players; p++) {
            uint64_t x = deal_seed ^ (0xA24BAED4963EE407ULL * (uint64_t)(p + 1));
            rng_seed(&rng[p], splitmix64_next(&x));
        }
        uint64_t fd = deal_seed;
        int first_dealer = (int)(splitmix64_next(&fd) % (uint64_t)players);
        if (sim_init(sim, &cfg, first_dealer, deal_seed, (1u << players) - 1) != SETUP_OK) { snprintf(err, cap, "sim_init"); free(sim); return false; }
        while (!game_is_over(&sim->g) && done < rounds) {
            if (!sim_start_round(sim)) { snprintf(err, cap, "sim_start_round"); free(sim); return false; }
            while (!round_is_over(&sim->r)) {
                int p = sim->r.current;
                Action a = seatbot_choose(&seats[p], &sim->r, &sim->info[p], &rng[p]);
                if (!round_is_legal(&sim->r, a)) { snprintf(err, cap, "illegale Aktion (Platz %d)", p + 1); free(sim); return false; }
                uint8_t rec[4] = {(uint8_t)p, a.type, a.card, (uint8_t)a.arg};
                feed(&h, rec, sizeof rec);
                if (!sim_step(sim, a, NULL)) { snprintf(err, cap, "sim_step"); free(sim); return false; }
            }
            sim_finish_round(sim);
            for (int p = 0; p < players; p++) feed_i32(&h, sim->g.points[p]);
            done++;
        }
    }
    free(sim);
    uint8_t d[32];
    sha256_final(&h, d);
    sha256_hex(d, hex);
    return true;
}

static bool file_hash(const char *path, char hex[65]) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    Sha256 h;
    sha256_init(&h);
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) sha256_update(&h, buf, n);
    fclose(f);
    uint8_t d[32];
    sha256_final(&h, d);
    sha256_hex(d, hex);
    return true;
}

int main(int argc, char **argv) {
    const char *policy = NULL, *wert = NULL, *file = NULL;
    int threads = 1, rounds = 200;
    bool neu = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--policy") && i + 1 < argc) policy = argv[++i];
        else if (!strcmp(argv[i], "--wert") && i + 1 < argc) wert = argv[++i];
        else if (!strcmp(argv[i], "--datei") && i + 1 < argc) file = argv[++i];
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) threads = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--runden") && i + 1 < argc) rounds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--neu")) neu = true;
        else { fprintf(stderr, "Unbekannte Angabe „%s“.\n", argv[i]); return 2; }
    }
    if (!policy || !wert || !file || threads < 1 || rounds < 1) {
        fprintf(stderr, "Verwendung: golden --policy <modell> --wert <wertnetz> --datei <datei.sha256> [--threads N] [--runden 200] [--neu]\n");
        return 2;
    }
    omp_set_num_threads(threads);
    nn_set_threads(threads);
    char lines[16][320];
    int nl = 0;
    double t0 = omp_get_wtime();
    for (int kind = 0; kind < 4; kind++)
        for (int players = 3; players <= 6; players++) {
            char hex[65], err[300];
            double t = omp_get_wtime();
            if (!run_one(kind, players, rounds, threads, policy, wert, hex, err, sizeof err)) {
                fprintf(stderr, "%s %dp: %s\n", LABELS[kind], players, err);
                return 2;
            }
            snprintf(lines[nl++], sizeof lines[0], "%s  %s %dp", hex, LABELS[kind], players);
            fprintf(stderr, "  %-20s %dp  %.1f s\n", LABELS[kind], players, omp_get_wtime() - t);
        }
    fprintf(stderr, "Gesamtlaufzeit (%d Threads): %.1f s\n", threads, omp_get_wtime() - t0);
    if (neu) {
        FILE *f = fopen(file, "w");
        if (!f) { fprintf(stderr, "„%s“ lässt sich nicht schreiben.\n", file); return 2; }
        char ph[65] = "?", wh[65] = "?";
        file_hash(policy, ph);
        file_hash(wert, wh);
        fprintf(f, "# Golden-Hashes (tests/golden_main.c, make test-golden). Nur für das Binary aus `make messung`.\n");
        fprintf(f, "# Runden je Spielerzahl: %d, Verteil-Seeds ab %llu, Such: 100 Welten.\n", rounds, (unsigned long long)GOLDEN_SEED_BASE);
        fprintf(f, "# policy %s sha256 %s\n# wert %s sha256 %s\n", policy, ph, wert, wh);
        for (int i = 0; i < nl; i++) fprintf(f, "%s\n", lines[i]);
        fclose(f);
        fprintf(stderr, "Neu geschrieben: %s\n", file);
        return 0;
    }
    FILE *f = fopen(file, "r");
    if (!f) { fprintf(stderr, "Golden-Datei „%s“ fehlt (mit --neu anlegen).\n", file); return 1; }
    char want[16][320];
    int nw = 0;
    char line[300];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        line[strcspn(line, "\r\n")] = 0;
        if (nw < 16) snprintf(want[nw++], sizeof want[0], "%s", line);
    }
    fclose(f);
    int bad = 0;
    if (nw != nl) { fprintf(stderr, "Golden-Datei hat %d Zeilen, erwartet %d.\n", nw, nl); bad++; }
    for (int i = 0; i < nl && i < nw; i++)
        if (strcmp(lines[i], want[i]) != 0) {
            fprintf(stderr, "ABWEICHUNG\n  soll: %s\n  ist:  %s\n", want[i], lines[i]);
            bad++;
        }
    if (bad) return 1;
    fprintf(stderr, "Golden: alle %d Hashes gleich (%d Threads).\n", nl, threads);
    return 0;
}
