/* Browser-Schnittstelle (wasm/api.c, wasm/PROTOKOLL.md P-01 … P-08, P-10, P-11). */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <time.h>

#include "api.c"   /* direkt eingebunden: der Test braucht die Wahrheit (g_game) für die Prüfung auf verdeckte Karten */
#include "core/fsutil.h"
#include "net_fuzz_core.h"
#include "test.h"

#define DIR "build/test-api"

static bool has(const char *json, const char *part) { return json && strstr(json, part) != NULL; }

static bool ok(const char *json) { return has(json, "\"protokoll\":1,\"ok\":true"); }

static bool error_code(const char *json, const char *code) {
    char want[80];
    snprintf(want, sizeof want, "\"ok\":false,\"fehler\":{\"code\":\"%s\"", code);
    return has(json, "\"protokoll\":1") && has(json, want);
}

/* Zahl hinter `"key":` (erste Fundstelle); def, wenn es sie nicht gibt. */
static long field(const char *json, const char *key, long def) {
    char k[64];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(json, k);
    return p ? strtol(p + strlen(k), NULL, 10) : def;
}

/* Alle "id"-Werte der Aktionen aus api_legal. */
static int legal_ids(int *ids) {
    const char *j = api_legal(), *p = strstr(j, "\"aktionen\":[");
    int n = 0;
    while (p && (p = strstr(p, "{\"id\":")) != NULL) {   /* Aktionen (mit "typ"), nicht die eingebetteten Karten */
        char *end;
        long id = strtol(p + 6, &end, 10);
        if (!strncmp(end, ",\"typ\"", 6)) ids[n++] = (int)id;
        p += 6;
    }
    return n;
}

/* Kartenmengen, die der Mensch kennen darf: eigene Hand, laufender und letzter Stich, aufgedeckte Karte (P-03). */
static CardSet visible_to_human(const Sim *sim, int human) {
    const InfoState *is = &sim->info[human];
    CardSet v = is->hand;
    for (int i = 0; i < is->trick_len; i++) v = cs_add(v, is->trick_card[i]);
    if (is->tricks_played > 0)
        for (int i = 0; i < sim->g.cfg.players; i++) v = cs_add(v, is->tricks[is->tricks_played - 1].cards[i]);
    if (card_is_valid(is->trump_card)) v = cs_add(v, is->trump_card);
    if (card_is_valid(is->pass_pick)) v = cs_add(v, is->pass_pick);
    return v;
}

static bool loaded;

static void load_test_models(void) {
    if (loaded) return;
    /* Das erste Laden lässt eine laufende Partie ohne Netz stehen (Modelle kommen im Browser im Hintergrund). */
    CHECK(ok(api_new_game("{\"spieler\":4,\"seed\":1,\"stufen\":\"leicht\"}")));
    fs_mkdirs(DIR);
    char err[200];
    CHECK(netfuzz_make_model(DIR "/policy.wznn", 4711, "32"));
    NetArch a;
    CHECK(net_arch_parse_wert(&a, FULL_FEATURE_DIM, "24"));
    Net *w = net_create(&a, 5);
    CHECK(w && net_save(w, DIR "/wert.wznn", false, err, sizeof err));
    net_free(w);
    size_t pl = (size_t)fs_file_size(DIR "/policy.wznn"), wl = (size_t)fs_file_size(DIR "/wert.wznn");
    uint8_t *pb = malloc(pl), *wb = malloc(wl);
    FILE *f = fopen(DIR "/policy.wznn", "rb");
    CHECK(f && fread(pb, 1, pl, f) == pl);
    if (f) fclose(f);
    f = fopen(DIR "/wert.wznn", "rb");
    CHECK(f && fread(wb, 1, wl, f) == wl);
    if (f) fclose(f);
    CHECK(error_code(api_load_models(wb, wl, pb, pl), "modell"));   /* vertauscht: klare Meldung */
    CHECK(ok(api_load_models(pb, pl, wb, wl)));
    CHECK(ok(api_state()));
    CHECK(ok(api_new_game("{\"spieler\":4,\"seed\":1,\"stufen\":\"schwer\"}")));
    CHECK(has(api_state(), "\"stufe\":\"schwer\",\"bot\":\"Such 500ms +Wert(S) +Prior\""));
    CHECK(ok(api_load_models(pb, pl, wb, wl)));   /* zweites Laden: die Bots zeigten auf die alten Modelle */
    CHECK(error_code(api_state(), "keine_partie"));
    free(pb);
    free(wb);
    loaded = true;
}

TEST(new_game_rejects_unknown_presets_and_variants, "P-02") {
    CHECK(error_code(api_state(), "keine_partie") || ok(api_state()));
    CHECK(error_code(api_new_game("{\"spieler\":4,\"seed\":1,\"regeln\":{\"preset\":\"klassisch\"}}"), "regeln"));
    CHECK(has(api_new_game("{\"spieler\":4,\"seed\":1,\"regeln\":{\"preset\":\"klassisch\"}}"), "25-jahre-hausregel"));
    CHECK(error_code(api_new_game("{\"spieler\":4,\"seed\":1,\"regeln\":{}}"), "regeln"));
    CHECK(error_code(api_new_game("{\"spieler\":4,\"seed\":1,\"regeln\":{\"preset\":\"25-jahre-hausregel\",\"varianten\":[\"ohne-hausregel\"]}}"), "regeln"));
    CHECK(error_code(api_new_game("{\"spieler\":4,\"seed\":1,\"regeln\":{\"preset\":\"25-jahre-hausregel\",\"sonderkarten\":[\"drache\",\"fee\"]}}"), "regeln"));
    CHECK(error_code(api_new_game("{\"spieler\":4,\"seed\":1,\"regeln\":{\"preset\":\"25-jahre-hausregel\",\"sonderkarten\":[\"drache\",\"drache\",\"fee\",\"bombe\",\"werwolf\",\"jongleur\",\"wolke\"]}}"), "regeln"));
    CHECK(ok(api_new_game("{\"spieler\":4,\"seed\":1,\"regeln\":{\"preset\":\"25-jahre-hausregel\",\"varianten\":[],"
                          "\"sonderkarten\":[\"wolke\",\"drache\",\"fee\",\"bombe\",\"werwolf\",\"jongleur\",\"gestaltwandler\"]}}")));
    CHECK(has(api_state(), "\"regeln\":{\"preset\":\"25-jahre-hausregel\",\"hausregel\":true,\"varianten\":[]"));
}

TEST(new_game_checks_the_configuration, "P-01") {
    const char *bad[] = {"", "{", "[]", "{\"spieler\":2,\"seed\":1}", "{\"spieler\":7,\"seed\":1}", "{\"spieler\":4}", "{\"spieler\":4,\"seed\":-1}",
                         "{\"spieler\":4,\"seed\":\"12x\"}", "{\"spieler\":4,\"seed\":1,\"mensch\":4}", "{\"spieler\":4,\"seed\":1,\"stufen\":[\"leicht\"]}",
                         "{\"spieler\":4,\"seed\":1,\"stufen\":\"orakel\"}", "{\"spieler\":4,\"seed\":1,\"stufen\":\"gibtsnicht\"}", "{\"spieler\":4.5,\"seed\":1}"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        const char *r = api_new_game(bad[i]);
        CHECK(has(r, "\"ok\":false,\"fehler\":{\"code\":"));
        if (ok(r)) printf("    angenommen: %s\n", bad[i]);
    }
    CHECK(ok(api_new_game("{\"spieler\":3,\"seed\":\"18446744073709551615\",\"mensch\":2,\"stufen\":[\"leicht\",\"zufall\"]}")));
    CHECK(field(api_state(), "mensch", -1) == 2);
    CHECK(has(api_state(), "{\"sitz\":0,\"mensch\":false,\"stufe\":\"leicht\",\"bot\":\"Heuristik\"}"));
    CHECK(has(api_state(), "{\"sitz\":1,\"mensch\":false,\"stufe\":\"zufall\",\"bot\":\"Zufall\"}"));
}

TEST(levels_with_nets_need_the_models, "P-05") {
    if (loaded) return;   /* nur ohne geladene Modelle prüfbar: läuft vor load_test_models */
    CHECK(error_code(api_new_game("{\"spieler\":4,\"seed\":1,\"stufen\":\"mittel\"}"), "modell"));
    CHECK(error_code(api_new_game("{\"spieler\":4,\"seed\":1,\"stufen\":\"schwer\"}"), "modell"));
    CHECK(ok(api_new_game("{\"spieler\":4,\"seed\":1,\"stufen\":\"leicht\"}")));
}

/* Spielt eine Partie: Mensch zufällig legal, Bots über api_bot_step. Prüft nach jedem Schritt, dass api_state keine Karte enthält,
 * die der Mensch nicht sehen darf, und liefert alle Ereignisse. */
static void play(const char *config, uint64_t seed, int *steps_out, char **events_out) {
    CHECK(ok(api_new_game(config)));
    Rng rng;
    rng_seed(&rng, seed);
    int ids[64], steps = 0;
    bool leak = false;
    for (int guard = 0; guard < 20000; guard++) {
        const char *st = api_state();
        CHECK(ok(st));
        if (has(st, "\"spielende\":true")) break;
        const Sim *sim = &g_game.sim;
        int human = (int)field(st, "mensch", -1);
        CardSet visible = visible_to_human(sim, human);
        for (const char *p = strstr(st, "{\"id\":"); p; p = strstr(p + 1, "{\"id\":")) {
            long id = strtol(p + 6, NULL, 10);
            if (!cs_contains(visible, (Card)id)) leak = true;
        }
        if (has(st, "\"menschAmZug\":true")) {
            int n = legal_ids(ids);
            CHECK(n > 0);
            if (n == 0) break;
            CHECK(error_code(api_bot_step(0), "mensch_am_zug"));
            CHECK(error_code(api_apply(9999), "illegale_aktion"));
            CHECK(ok(api_apply(ids[rng_below(&rng, (uint64_t)n)])));
        } else {
            CHECK(legal_ids(ids) == 0);
            CHECK(error_code(api_apply(0), "nicht_am_zug"));
            CHECK(ok(api_bot_step(0)));
        }
        steps++;
    }
    CHECK(!leak);
    CHECK(error_code(api_bot_step(0), "spiel_vorbei"));
    CHECK(error_code(api_apply(0), "spiel_vorbei"));
    *steps_out = steps;
    *events_out = strdup(api_events_since(0));
}

TEST(full_games_with_a_random_human_reveal_no_hidden_cards, "P-03/P-06") {
    load_test_models();
    const char *configs[] = {
        "{\"spieler\":3,\"seed\":11,\"stufen\":\"leicht\"}",
        "{\"spieler\":4,\"seed\":12,\"mensch\":1,\"stufen\":[\"leicht\",\"mittel\",\"zufall\"]}",
        "{\"spieler\":6,\"seed\":13,\"mensch\":5,\"stufen\":\"such:samples=4,zeit=1ms\"}",
        "{\"spieler\":5,\"seed\":14,\"mensch\":3,\"stufen\":[\"schwer\",\"mittel\",\"leicht\",\"such:samples=3\"]}",
    };
    int games = (int)test_n(4, 2);
    for (int i = 0; i < games; i++) {
        int steps;
        char *ev;
        play(configs[i], 100 + (uint64_t)i, &steps, &ev);
        CHECK(has(ev, "\"typ\":\"spielende\""));
        CHECK(has(ev, "\"typ\":\"rundenstart\",\"runde\":1,"));
        printf("    %s: %d Schritte\n", configs[i], steps);
        free(ev);
    }
}

TEST(same_seed_gives_the_same_game_and_events_since_are_consistent, "P-06/P-07") {
    int s1, s2;
    char *e1, *e2;
    play("{\"spieler\":4,\"seed\":77,\"stufen\":\"leicht\"}", 5, &s1, &e1);
    play("{\"spieler\":4,\"seed\":77,\"stufen\":\"leicht\"}", 5, &s2, &e2);
    CHECK(s1 == s2 && strcmp(e1, e2) == 0);
    long total = field(e1, "anzahl", -1);
    CHECK(total > 100);
    const char *tail = api_events_since((int)total - 1);
    CHECK(ok(tail) && has(tail, "\"typ\":\"spielende\""));
    CHECK(error_code(api_events_since((int)total + 1), "bereich"));
    free(e1);
    free(e2);
}

TEST(legal_lists_types_texts_and_the_blocked_bid, "P-04") {
    /* Suche eine Partie, in der der Mensch als Letzter ansagt und eine Zahl gesperrt ist. */
    bool seen_block = false;
    for (int seed = 1; seed < 200 && !seen_block; seed++) {
        char cfg[120];
        snprintf(cfg, sizeof cfg, "{\"spieler\":3,\"seed\":%d,\"stufen\":\"leicht\"}", seed);
        CHECK(ok(api_new_game(cfg)));
        for (int guard = 0; guard < 50; guard++) {
            const char *l = api_legal();
            if (has(l, "\"phase\":\"ansage\"") && has(l, "\"menschAmZug\":true")) {
                CHECK(has(l, "\"typ\":\"ansage\",\"text\":\"0 Stiche ansagen\",\"wert\":0"));
                if (has(l, "\"gesperrt\":[{\"typ\":\"ansage\"")) {
                    CHECK(has(l, "\"grund\":\"Hausregel"));
                    seen_block = true;
                }
                break;
            }
            if (has(l, "\"menschAmZug\":true")) break;
            CHECK(ok(api_bot_step(0)));
        }
    }
    CHECK(seen_block);
}

TEST(sha256_matches_the_known_value, "P-08") {
    CHECK(has(api_sha256((const uint8_t *)"abc", 3), "\"sha256\":\"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\""));
}

/* Dauer eines Bot-Zugs in ms. Die Partie wird vorher mit schnellen Bots bis zur ersten Ansage eines Bots in Runde 6 gespielt: Dort
 * hat die Suche mehrere Kandidaten, und das Zeitbudget endet vor der Höchstzahl der Welten. */
static double timed_bot_step(int zeit_ms) {
    CHECK(ok(api_new_game("{\"spieler\":4,\"seed\":21,\"stufen\":\"schwer\"}")));
    SeatBot strong[MAX_PLAYERS];
    memcpy(strong, g_game.bots, sizeof strong);
    char err[200];
    for (int p = 1; p < 4; p++) CHECK(bot_create("heuristik", BOT_FOR_SOLO, &g_game.bots[p], err, sizeof err));
    while (!(g_game.sim.r.round == 6 && g_game.sim.r.phase == PHASE_BIDDING && to_move() != g_game.human)) {
        if (to_move() == g_game.human) {
            int ids[MAX_LEGAL_ACTIONS];
            CHECK(legal_ids(ids) > 0 && ok(api_apply(ids[0])));
        } else {
            CHECK(ok(api_bot_step(0)));
        }
    }
    memcpy(g_game.bots, strong, sizeof strong);
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    CHECK(ok(api_bot_step(zeit_ms)));
    clock_gettime(CLOCK_MONOTONIC, &b);
    return (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
}

TEST(thinking_time_of_the_hard_level_is_bounded, "P-10") {
    load_test_models();
    double low = timed_bot_step(100), high = timed_bot_step(1200), capped = timed_bot_step(60000);
    printf("    100 → %.0f ms, 1200 → %.0f ms, 60000 → %.0f ms\n", low, high, capped);
    CHECK(low >= API_BEDENKZEIT_MIN - 5 && low < 1150);
    CHECK(high >= 1195);
    CHECK(capped >= API_BEDENKZEIT_MAX - 5 && capped < 5000);
}

static void checksum(char hex[65]) { api_zustand_pruefsumme(hex); }

/* --- Suche in Scheiben (P-12) ------------------------------------------------------------------------------------------------ */

/* Bot-Zug über api_bot_begin und api_bot_slice (Scheiben zu 1 ms); `hurry`: ab der zweiten Scheibe beeilen. *searched: mit Suche. */
static const char *sliced_bot_step(int zeit_ms, bool hurry, int *searched) {
    const char *r = api_bot_begin(zeit_ms);
    if (has(r, "\"rechnet\":true")) ++*searched;
    for (int k = 0; ok(r) && has(r, "\"rechnet\":true"); k++) r = api_bot_slice(1, hurry && k > 0);
    return r;
}

TEST(bot_moves_in_slices_equal_bot_step_with_a_fixed_number_of_worlds, "P-12") {
    load_test_models();
    /* Feste Weltzahl mit Prior und Wertnetz (Testmodelle): dieselbe Partie, ob am Stück, in Scheiben oder in Scheiben mit beeilen. */
    int games = (int)test_n(24, 2), searched = 0, mismatch = 0;
    for (int g = 0; g < games; g++) {
        char cfg[200];
        snprintf(cfg, sizeof cfg, "{\"spieler\":%d,\"mensch\":%d,\"seed\":%d,\"stufen\":\"such:samples=%d,threads=1\"}", 3 + g % 4, g % 3,
                 9100 + g, g % 2 ? 24 : 70);
        char ref[65] = "", hex[65];
        for (int mode = 0; mode < 3; mode++) {
            CHECK(ok(api_new_game(cfg)));
            Rng human;
            rng_seed(&human, 77 + (uint64_t)g);
            for (int n = 0; n < 80 && !g_game.over; n++) {
                if (to_move() == g_game.human) {
                    int ids[MAX_LEGAL_ACTIONS];
                    int k = legal_ids(ids);
                    CHECK(k > 0 && ok(api_apply(ids[rng_below(&human, (uint64_t)k)])));
                } else {
                    CHECK(ok(mode == 0 ? api_bot_step(0) : sliced_bot_step(0, mode == 2, &searched)));
                }
            }
            checksum(hex);
            if (mode == 0) memcpy(ref, hex, sizeof ref);
            else if (strcmp(ref, hex)) mismatch++;
        }
    }
    printf("    %d Partien je dreimal, %d Bot-Züge in Scheiben: %d Abweichungen\n", games, searched, mismatch);
    CHECK_EQ_INT(mismatch, 0);
    CHECK(searched > games * 2 * 15);
}

TEST(hurry_ends_a_timed_search_early, "P-12") {
    load_test_models();
    /* Stufe schwer mit 1500 ms: nach 100 ms beeilen; der Zug kommt deutlich vor dem Ende der Bedenkzeit. */
    CHECK(ok(api_new_game("{\"spieler\":4,\"seed\":21,\"stufen\":\"schwer\"}")));
    SeatBot strong[MAX_PLAYERS];
    memcpy(strong, g_game.bots, sizeof strong);
    char err[200];
    for (int p = 1; p < 4; p++) CHECK(bot_create("heuristik", BOT_FOR_SOLO, &g_game.bots[p], err, sizeof err));
    while (!(g_game.sim.r.round == 6 && g_game.sim.r.phase == PHASE_BIDDING && to_move() != g_game.human)) {
        if (to_move() == g_game.human) {
            int ids[MAX_LEGAL_ACTIONS];
            CHECK(legal_ids(ids) > 0 && ok(api_apply(ids[0])));
        } else {
            CHECK(ok(api_bot_step(0)));
        }
    }
    memcpy(g_game.bots, strong, sizeof strong);
    int actions = g_game.act_n;
    struct timespec a, b, c;
    clock_gettime(CLOCK_MONOTONIC, &a);
    const char *r = api_bot_begin(1500);
    CHECK(has(r, "\"rechnet\":true"));
    CHECK(error_code(api_bot_begin(1500), "suche_laeuft"));
    CHECK(error_code(api_bot_step(0), "suche_laeuft"));
    double t = 0;
    for (;;) {
        clock_gettime(CLOCK_MONOTONIC, &b);
        t = (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6;
        if (t >= 100) break;
        r = api_bot_slice(25, 0);
        CHECK(has(r, "\"rechnet\":true"));
        CHECK(field(r, "welten", -1) >= 0);
    }
    int slices = 0;
    do { r = api_bot_slice(25, 1); slices++; } while (has(r, "\"rechnet\":true"));
    clock_gettime(CLOCK_MONOTONIC, &c);
    double after = (double)(c.tv_sec - b.tv_sec) * 1e3 + (double)(c.tv_nsec - b.tv_nsec) / 1e6;
    printf("    beeilen nach %.0f ms: Zug %.1f ms später (%d Scheiben)\n", t, after, slices);
    CHECK(ok(r) && has(r, "\"ereignisse\":"));
    CHECK_EQ_INT(g_game.act_n, actions + 1);
    CHECK(t + after < 1000);
    CHECK(error_code(api_bot_slice(25, 0), "keine_suche"));
    /* Eine neue Partie verwirft eine laufende Suche. */
    CHECK(ok(api_new_game("{\"spieler\":3,\"seed\":5,\"mensch\":1,\"stufen\":\"such:samples=500,threads=1\"}")));
    r = api_bot_begin(0);
    CHECK(has(r, "\"rechnet\":true"));
    CHECK(ok(api_new_game("{\"spieler\":3,\"seed\":5,\"mensch\":1,\"stufen\":\"leicht\"}")));
    CHECK(error_code(api_bot_slice(25, 0), "keine_suche"));
    r = api_bot_begin(0);   /* leicht: ohne Suche, Antwort wie api_bot_step */
    CHECK(ok(r) && has(r, "\"ereignisse\":") && !has(r, "rechnet"));
}

/* --- Spielstand (P-11) ------------------------------------------------------------------------------------------------------ */

/* Der Spielstand aus api_export (Inhalt von "stand") als eigene Kopie. */
static char *export_stand(void) {
    const char *r = api_export();
    CHECK(ok(r));
    const char *p = strstr(r, "\"stand\":");
    if (!p) return strdup("");
    char *s = strdup(p + 8);
    s[strlen(s) - 1] = 0;   /* schließende Klammer der Antwort */
    return s;
}



/* Ein Schritt der Partie: Mensch wählt zufällig unter den legalen Aktionen, sonst zieht der Bot. false nach dem Ende. */
static bool step(Rng *human) {
    if (g_game.over) return false;
    if (to_move() == g_game.human) {
        int ids[MAX_LEGAL_ACTIONS];
        int n = legal_ids(ids);
        CHECK(n > 0);
        if (n == 0) return false;
        CHECK(ok(api_apply(ids[rng_below(human, (uint64_t)n)])));
    } else {
        const char *r = api_bot_step(0);
        CHECK(ok(r));
        if (!ok(r)) return false;
    }
    return true;
}

static const char *const RT_LEVELS[] = {"leicht", "zufall", "mittel", "such:samples=2,threads=1", "netz:temp=0.7"};

static void roundtrip_config(int g, char *cfg, size_t cap) {
    int players = 3 + g % 4, human = (g / 4) % players;
    int len = snprintf(cfg, cap, "{\"spieler\":%d,\"mensch\":%d,\"seed\":\"%llu\",\"stufen\":", players, human,
                       (unsigned long long)(0x5EED0000ULL + (uint64_t)g * 7919));
    if (g % 7 == 0) {   /* eine Stufe für alle als Text */
        snprintf(cfg + len, cap - (size_t)len, "\"%s\"}", RT_LEVELS[(g / 7) % 3]);
        return;
    }
    len += snprintf(cfg + len, cap - (size_t)len, "[");
    for (int p = 0, k = 0; p < players; p++) {
        if (p == human) continue;
        /* such:samples erst ab und zu: die Suche ist im Debug-Build langsam */
        int lv = (g + 3 * p) % 5;
        if (lv == 3 && g % 3) lv = 0;
        len += snprintf(cfg + len, cap - (size_t)len, "%s\"%s\"", k++ ? "," : "", RT_LEVELS[lv]);
    }
    snprintf(cfg + len, cap - (size_t)len, "]}");
}

TEST(export_and_import_continue_the_game_exactly, "P-11") {
    load_test_models();
    /* 500 Partien im vollen Umfang (make check, wasm/test.sh), 16 in make test: im Debug-Build mit ASan dauern 500 rund 2 min. */
    int games = (int)test_n(500, 16);
    int mid_trick = 0, special = 0, bots_to_move = 0, human_to_move = 0, at_start = 0, mismatch = 0;
    long total_actions = 0;
    for (int g = 0; g < games; g++) {
        char cfg[300];
        roundtrip_config(g, cfg, sizeof cfg);
        /* Durchlauf ohne Unterbrechung: Länge und Endzustand */
        CHECK(ok(api_new_game(cfg)));
        Rng human;
        rng_seed(&human, 4242 + (uint64_t)g);
        int len = 0;
        while (step(&human)) len++;
        char end_ref[65];
        checksum(end_ref);
        char *events_ref = strdup(api_events_since(0));
        total_actions += g_game.act_n;

        /* Derselbe Ablauf mit Export und Import an einer zufälligen Stelle */
        Rng pick;
        rng_seed(&pick, 99 + (uint64_t)g);
        int cut = (int)rng_below(&pick, (uint64_t)len + 1);
        CHECK(ok(api_new_game(cfg)));
        rng_seed(&human, 4242 + (uint64_t)g);
        for (int i = 0; i < cut; i++) step(&human);
        const RoundState *r = &g_game.sim.r;
        mid_trick += r->phase == PHASE_PLAY && r->trick_len > 0;
        special += r->phase == PHASE_TRUMP_CHOICE || r->phase == PHASE_WEREWOLF_CHOICE || r->phase == PHASE_JUGGLER_PASS || r->phase == PHASE_CLOUD_ADJUST;
        bots_to_move += !g_game.over && to_move() != g_game.human;
        human_to_move += !g_game.over && to_move() == g_game.human;
        at_start += cut == 0;
        char before[65], after[65];
        checksum(before);
        char *stand = export_stand();
        /* Eine andere Partie dazwischen: der Import ersetzt sie vollständig. */
        CHECK(ok(api_new_game("{\"spieler\":5,\"seed\":3,\"stufen\":\"zufall\"}")));
        Rng other;
        rng_seed(&other, 1);
        for (int i = 0; i < 5; i++) step(&other);
        const char *im = api_import(stand);
        CHECK(ok(im));
        checksum(after);
        bool same = strcmp(before, after) == 0;
        char *again = export_stand();
        same &= strcmp(stand, again) == 0;
        while (step(&human)) {}
        char end[65];
        checksum(end);
        same &= strcmp(end, end_ref) == 0 && strcmp(api_events_since(0), events_ref) == 0;
        if (!same && mismatch++ < 3) printf("    Abweichung: Partie %d (%s), Schnitt nach %d von %d Schritten\n", g, cfg, cut, len);
        free(again);
        free(stand);
        free(events_ref);
    }
    CHECK(mismatch == 0);
    printf("    %d Partien, %ld Aktionen; Schnitt mitten im Stich %d, vor Sonderentscheidung %d, Bots am Zug %d, Mensch am Zug %d, am Anfang %d\n",
           games, total_actions, mid_trick, special, bots_to_move, human_to_move, at_start);
    CHECK(mid_trick > 0 && special > 0 && bots_to_move > 0 && human_to_move > 0);
}

TEST(import_does_not_recompute_bot_moves, "P-11") {
    load_test_models();
    /* Bots mit Zeitbudget sind nicht reproduzierbar; der Import übernimmt ihre Züge aus der Liste. */
    for (int g = 0; g < 3; g++) {
        char cfg[160];
        snprintf(cfg, sizeof cfg, "{\"spieler\":%d,\"seed\":%d,\"stufen\":\"such:zeit=1ms\"}", 3 + g, 500 + g);
        CHECK(ok(api_new_game(cfg)));
        Rng human;
        rng_seed(&human, 7);
        for (int i = 0; i < 40 + 30 * g; i++) step(&human);
        char before[65], after[65];
        checksum(before);
        char *stand = export_stand();
        CHECK(ok(api_import(stand)));
        checksum(after);
        CHECK(strcmp(before, after) == 0);
        free(stand);
    }
}

/* Ersetzt die erste Fundstelle von `from` in `s` durch `to` (neue Kopie). */
static char *replace_once(const char *s, const char *from, const char *to) {
    const char *p = strstr(s, from);
    if (!p) return strdup(s);
    size_t a = (size_t)(p - s), n = strlen(s) - strlen(from) + strlen(to);
    char *out = malloc(n + 1);
    memcpy(out, s, a);
    strcpy(out + a, to);
    strcat(out, p + strlen(from));
    return out;
}

/* Hängt die Aktion `id` an die Liste des Spielstands an. */
static char *append_action(const char *stand, int id) {
    char tail[24];
    snprintf(tail, sizeof tail, "%s%d]}", has(stand, "\"aktionen\":[]") ? "" : ",", id);
    size_t n = strlen(stand);
    char *out = malloc(n + sizeof tail);
    memcpy(out, stand, n - 2);
    strcpy(out + n - 2, tail);
    return out;
}

/* Der Import muss mit `code` scheitern, und die laufende Partie bleibt genau, wie sie war. */
static void expect_rejected(const char *stand, const char *code) {
    char before[65], after[65];
    checksum(before);
    const char *r = api_import(stand);
    bool good = error_code(r, code);
    CHECK(good);
    if (!good) printf("    erwartet %s, erhalten %.200s\n", code, r);
    checksum(after);
    CHECK(strcmp(before, after) == 0);
}

TEST(import_rejects_manipulated_saves, "P-11") {
    CHECK(ok(api_new_game("{\"spieler\":4,\"seed\":31,\"stufen\":[\"leicht\",\"zufall\",\"leicht\"]}")));
    char *fresh = export_stand();
    CHECK(has(fresh, "{\"format\":1,\"preset\":\"25-jahre-hausregel\",\"config\":{\"spieler\":4,\"mensch\":0,\"stufen\":[\"leicht\",\"zufall\",\"leicht\"]},"
                     "\"seed\":\"31\",\"aktionen\":["));
    Rng human;
    rng_seed(&human, 3);
    for (int i = 0; i < 37; i++) step(&human);
    char *stand = export_stand();

    /* illegale Aktion: jede Nummer, die jetzt nicht erlaubt ist, hinten angehängt */
    int illegal = 0;
    for (int id = 0; id < NUM_ACTIONS; id++) {
        Action a = action_from_index(id);
        if (a.type != ACT_NONE && round_is_legal(&g_game.sim.r, a)) continue;
        char *bad = append_action(stand, id);
        expect_rejected(bad, "illegale_aktion");
        free(bad);
        illegal++;
    }
    CHECK(illegal > 100);
    /* … und eine legale Aktion an einer fremden Stelle: die erste Aktion durch eine andere ersetzen */
    {
        char first[40], other[40];
        int a0 = g_game.acts[0];
        snprintf(first, sizeof first, "\"aktionen\":[%d,", a0);
        snprintf(other, sizeof other, "\"aktionen\":[%d,", a0 == ACT_BID_BASE + 20 ? ACT_BID_BASE + 19 : ACT_BID_BASE + 20);
        char *bad = replace_once(stand, first, other);
        expect_rejected(bad, "illegale_aktion");
        free(bad);
    }
    /* Aufbau, Format, Preset */
    char *b;
    expect_rejected(b = replace_once(stand, "\"format\":1", "\"format\":2"), "format"), free(b);
    expect_rejected(b = replace_once(stand, "\"format\":1,", ""), "spielstand"), free(b);
    expect_rejected(b = replace_once(stand, "25-jahre-hausregel", "klassisch"), "regeln"), free(b);
    expect_rejected(b = replace_once(stand, "\"spieler\":4", "\"spieler\":7"), "konfiguration"), free(b);
    expect_rejected(b = replace_once(stand, "\"zufall\"", "\"orakel\""), "stufe"), free(b);
    expect_rejected(b = replace_once(stand, "\"seed\":\"31\"", "\"seed\":\"x\""), "spielstand"), free(b);
    expect_rejected(b = replace_once(stand, "\"aktionen\":[", "\"aktionen\":[169,"), "spielstand"), free(b);
    expect_rejected(b = replace_once(stand, "\"aktionen\":[", "\"aktionen\":[-1,"), "spielstand"), free(b);
    expect_rejected(b = replace_once(stand, "\"aktionen\":[", "\"aktionen\":[\"a\","), "spielstand"), free(b);
    expect_rejected(b = replace_once(stand, "\"aktionen\":[", "\"aktionen\":[1.5,"), "spielstand"), free(b);
    expect_rejected("", "spielstand");
    expect_rejected("null", "spielstand");
    expect_rejected("[1,2]", "spielstand");
    /* Andere Spielerzahl, gleiche Aktionen: scheitert an der Legalität oder an der Konfiguration, nie mit halbem Zustand */
    b = replace_once(stand, "\"spieler\":4", "\"spieler\":3");
    char before[65], after[65];
    checksum(before);
    CHECK(!ok(api_import(b)));
    checksum(after);
    CHECK(strcmp(before, after) == 0);
    free(b);
    /* abgeschnitten: jeder echte Anfang des Spielstands */
    size_t n = strlen(stand);
    int rejected = 0;
    for (size_t cut = 0; cut < n; cut++) {
        char *t = strndup(stand, cut);
        const char *r = api_import(t);
        rejected += error_code(r, "spielstand");
        free(t);
    }
    CHECK(rejected == (int)n);
    checksum(after);
    CHECK(strcmp(before, after) == 0);
    /* Ende der Partie: danach ist keine Aktion mehr erlaubt */
    while (step(&human)) {}
    char *done = export_stand();
    CHECK(has(api_export(), "\"spielende\":true"));
    CHECK(ok(api_import(done)) && has(api_state(), "\"spielende\":true"));
    b = append_action(done, ACT_BID_BASE);
    expect_rejected(b, "illegale_aktion");
    free(b);
    /* Die Partie läuft nach allen Ablehnungen normal: ein gültiger Stand lässt sich laden und zu Ende spielen. */
    CHECK(ok(api_import(stand)));
    while (step(&human)) {}
    CHECK(g_game.over);
    CHECK(error_code(api_export(), "keine_partie") || ok(api_export()));
    free(done);
    free(stand);
    free(fresh);
}

TEST(size_of_a_save_after_a_long_game, "P-11") {
    /* 3 Spieler, 20 Runden: die längste Partie */
    size_t longest = 0;
    int acts = 0;
    for (int seed = 1; seed <= 10; seed++) {
        char cfg[120];
        snprintf(cfg, sizeof cfg, "{\"spieler\":3,\"seed\":%d,\"stufen\":\"leicht\"}", seed);
        CHECK(ok(api_new_game(cfg)));
        Rng human;
        rng_seed(&human, (uint64_t)seed);
        while (step(&human)) {
            char *s = export_stand();
            size_t n = strlen(s);
            if (n > longest) longest = n, acts = g_game.act_n;
            free(s);
        }
    }
    printf("    größter Spielstand (3 Spieler, 20 Runden, 10 Partien): %zu Byte, %d Aktionen\n", longest, acts);
    CHECK(longest > 1000 && longest < 8000);
}

TEST(import_of_levels_with_nets_needs_the_models, "P-11/P-05") {
    if (loaded) return;   /* läuft vor load_test_models */
    CHECK(ok(api_new_game("{\"spieler\":3,\"seed\":5,\"stufen\":\"leicht\"}")));
    char *stand = export_stand();
    char *b = replace_once(stand, "\"stufen\":[\"leicht\"", "\"stufen\":[\"mittel\"");
    expect_rejected(b, "modell");
    free(b);
    free(stand);
}

/* --- Ansagen, Stiche und Punkte in api_state gegen die Ereignisse --------------------------------------------------------- */

/* Liest die Liste `"key":[…]` (Zahlen oder null, null als −1). Anzahl der Einträge. */
static int list_field(const char *json, const char *key, int *out) {
    char k[32];
    snprintf(k, sizeof k, "\"%s\":[", key);
    const char *p = strstr(json, k);
    if (!p) return -1;
    p += strlen(k);
    int n = 0;
    while (*p != ']' && n < MAX_PLAYERS) {
        if (!strncmp(p, "null", 4)) { out[n++] = -1; p += 4; }
        else { char *end; out[n++] = (int)strtol(p, &end, 10); p = end; }
        if (*p == ',') p++;
    }
    return n;
}

/* Rechnet die Partie unabhängig von der Engine mit: Ansagen und Stiche aus den Ereignissen, Punkte nach der Regel (20 + 10 je
 * Stich bei Treffer, sonst −10 je Stich daneben). Nach jedem Schritt muss api_state dasselbe sagen, die Rundenabrechnung ebenso. */
TEST(state_and_round_results_match_the_events, "P-03/P-07") {
    long tricks = 0, bombs = 0, last_tricks = 0, rounds = 0, zero_bids = 0, open_bids = 0, mismatches = 0;
    int games = (int)test_n(200, 80);   /* durch 4 teilbar: je Spielerzahl gleich viele */
    for (int g = 0; g < games; g++) {
        int n = 3 + g % 4;
        char cfg[120];
        snprintf(cfg, sizeof cfg, "{\"spieler\":%d,\"seed\":%d,\"stufen\":\"leicht\"}", n, 9000 + g);
        CHECK(ok(api_new_game(cfg)));
        Rng rng;
        rng_seed(&rng, (uint64_t)g);
        int bids[MAX_PLAYERS], won[MAX_PLAYERS] = {0}, total[MAX_PLAYERS] = {0}, seen = 0, round = 1, played = 0;
        for (int p = 0; p < MAX_PLAYERS; p++) bids[p] = -1;
        for (int guard = 0; guard < 20000; guard++) {
            const char *ev = api_events_since(seen);
            int count = (int)field(ev, "anzahl", seen);
            for (const char *e = strstr(ev, "{\"n\":"); e; e = strstr(e + 1, "{\"n\":")) {
                const char *t = strstr(e, "\"typ\":\"") + 7;
                int a[MAX_PLAYERS];
                if (!strncmp(t, "rundenstart\"", 12)) {
                    round = (int)field(e, "runde", -1);
                    played = 0;
                    for (int p = 0; p < n; p++) { bids[p] = -1; won[p] = 0; }
                } else if (!strncmp(t, "ansage\"", 7)) {
                    bids[field(e, "spieler", 0)] = (int)field(e, "wert", -1);
                } else if (!strncmp(t, "wolke\"", 6)) {
                    bids[field(e, "spieler", 0)] = (int)field(e, "ansage", -1);
                } else if (!strncmp(t, "stich\"", 6)) {
                    tricks++;
                    if (++played == round) last_tricks++;
                    const char *bomb = strstr(e, "\"bombe\":");
                    if (bomb && !strncmp(bomb + 8, "true", 4)) bombs++;
                    else won[field(e, "gewinner", 0)]++;
                } else if (!strncmp(t, "rundenende\"", 11)) {
                    rounds++;
                    CHECK_EQ_INT(list_field(e, "ansagen", a), n);
                    for (int p = 0; p < n; p++) mismatches += a[p] != bids[p];
                    CHECK_EQ_INT(list_field(e, "stiche", a), n);
                    for (int p = 0; p < n; p++) mismatches += a[p] != won[p];
                    int pts[MAX_PLAYERS];
                    CHECK_EQ_INT(list_field(e, "punkte", pts), n);
                    CHECK_EQ_INT(list_field(e, "gesamt", a), n);
                    for (int p = 0; p < n; p++) {
                        int want = bids[p] == won[p] ? 20 + 10 * won[p] : -10 * abs(bids[p] - won[p]);
                        total[p] += want;
                        mismatches += pts[p] != want || a[p] != total[p];
                    }
                }
            }
            seen = count;
            const char *st = api_state();
            int a[MAX_PLAYERS];
            CHECK_EQ_INT(list_field(st, "punkte", a), n);
            for (int p = 0; p < n; p++) mismatches += a[p] != total[p];
            if (has(st, "\"spielende\":true")) break;
            CHECK_EQ_INT(list_field(st, "ansagen", a), n);
            for (int p = 0; p < n; p++) {
                mismatches += a[p] != bids[p];
                open_bids += a[p] < 0;
                zero_bids += a[p] == 0;
            }
            CHECK_EQ_INT(list_field(st, "stiche", a), n);
            for (int p = 0; p < n; p++) mismatches += a[p] != won[p];
            if (has(st, "\"menschAmZug\":true")) {
                int ids[64], k = legal_ids(ids);
                CHECK(k > 0 && ok(api_apply(ids[rng_below(&rng, (uint64_t)k)])));
            } else {
                CHECK(ok(api_bot_step(0)));
            }
        }
        CHECK(g_game.over);
    }
    CHECK_EQ_INT(mismatches, 0);
    CHECK(tricks > 0 && bombs > 0 && zero_bids > 0 && open_bids > 0);
    CHECK_EQ_INT(rounds, games / 4 * (20 + 15 + 12 + 10));
    CHECK(last_tricks == rounds);
    printf("    %d Partien, %ld Runden, %ld Stiche (%ld mit Bombe): %ld Abweichungen\n", games, rounds, tricks, bombs, mismatches);
}

/* --- Wolke über die Schnittstelle (Etappe W5) ------------------------------------------------------------------------------ */

/* Text des Objekts `"key":{…}` bzw. `null` in `json` (erste Fundstelle), in `out`. */
static void object_field(const char *json, const char *key, char *out, size_t cap) {
    char k[32];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(json, k);
    out[0] = 0;
    if (!p) return;
    p += strlen(k);
    size_t n = 0;
    if (*p == '{') {
        while (p[n] && p[n] != '}') n++;
        n++;
    } else {
        while (p[n] && p[n] != ',' && p[n] != '}') n++;
    }
    snprintf(out, cap, "%.*s", (int)n, p);
}

/* Gewinnt jemand einen Stich mit der Wolke (ohne Bombe), kommt als Nächstes nach einer etwaigen Weitergabe sein Ereignis „wolke“
 * mit der Ansage vorher und nachher (±1); api_state und rundenende nennen dieselbe Änderung, die Rundenabrechnung wertet die neue
 * Ansage. Geprüft für Mensch und Bots, Jongleur im selben, einem früheren oder späteren Stich, und über Export und Import. */
TEST(cloud_changes_reach_state_events_and_scoring, "P-03/P-07/R-27") {
    long cases[6] = {0};   /* Mensch gewinnt, Bot gewinnt, Jongleur im selben Stich, Jongleur in anderem Stich, Bombe, Import */
    long bad = 0;
    int games = (int)test_n(400, 60);
    for (int g = 0; g < games; g++) {
        int n = 3 + g % 4;
        char cfg[160];
        snprintf(cfg, sizeof cfg, "{\"spieler\":%d,\"mensch\":%d,\"seed\":%d,\"stufen\":\"leicht\"}", n, (g / 4) % n, 31000 + g);
        CHECK(ok(api_new_game(cfg)));
        Rng human;
        rng_seed(&human, 77 + (uint64_t)g);
        int seen = 0, pending = -1, bids[MAX_PLAYERS] = {0}, won[MAX_PLAYERS] = {0};
        bool juggler_round = false, cloud_round = false, cloud_with_juggler = false;
        char want[80] = "null";
        do {
            const char *ev = api_events_since(seen);
            seen = (int)field(ev, "anzahl", seen);
            for (const char *e = strstr(ev, "{\"n\":"); e; e = strstr(e + 1, "{\"n\":")) {
                const char *t = strstr(e, "\"typ\":\"") + 7, *next = strstr(e + 1, "{\"n\":");
                if (!strncmp(t, "rundenstart\"", 12)) {
                    juggler_round = cloud_round = cloud_with_juggler = false;
                    memset(won, 0, sizeof won);
                    snprintf(want, sizeof want, "null");
                } else if (!strncmp(t, "ansage\"", 7)) {
                    bids[field(e, "spieler", 0)] = (int)field(e, "wert", -1);
                } else if (!strncmp(t, "stich\"", 6)) {
                    bad += pending >= 0;   /* ein weiterer Stich, ohne dass die Wolke gewirkt hat */
                    const char *cl = strstr(e, "{\"id\":65,"), *jo = strstr(e, "{\"id\":64,"), *bomb = strstr(e, "\"bombe\":true");
                    bool has_cloud = cl && (!next || cl < next), has_jo = jo && (!next || jo < next), bombed = bomb && (!next || bomb < next);
                    int w = (int)field(e, "gewinner", -1);
                    if (has_jo) juggler_round = true;
                    if (has_cloud) {
                        cloud_round = true;
                        cloud_with_juggler = has_jo;
                        if (bombed) cases[4]++;
                        else pending = w;
                    }
                    if (!bombed) won[w]++;
                } else if (!strncmp(t, "wolke\"", 6)) {
                    int p = (int)field(e, "spieler", -1), from = (int)field(e, "von", -9), to = (int)field(e, "ansage", -9);
                    bad += p != pending || from != bids[p] || (to != from + 1 && to != from - 1) || to != from + (int)field(e, "delta", 0);
                    cases[p == g_game.human ? 0 : 1]++;
                    if (cloud_with_juggler) cases[2]++;
                    bids[p] = to;
                    snprintf(want, sizeof want, "{\"spieler\":%d,\"von\":%d,\"auf\":%d}", p, from, to);
                    pending = -1;
                } else if (!strncmp(t, "rundenende\"", 11)) {
                    bad += pending >= 0;
                    pending = -1;
                    if (cloud_round && juggler_round && !cloud_with_juggler) cases[3]++;
                    char got[80];
                    object_field(e, "wolke", got, sizeof got);
                    bad += strcmp(got, want) != 0;
                    int a[MAX_PLAYERS], pts[MAX_PLAYERS];
                    list_field(e, "ansagen", a);
                    list_field(e, "punkte", pts);
                    for (int p = 0; p < n; p++)
                        bad += a[p] != bids[p] || pts[p] != (bids[p] == won[p] ? 20 + 10 * won[p] : -10 * abs(bids[p] - won[p]));
                }
            }
            if (g_game.over) break;
            char got[80];
            object_field(api_state(), "wolke", got, sizeof got);
            bad += strcmp(got, want) != 0;
            /* Nach einer Wolke-Änderung ab und zu exportieren und importieren: die Angabe kommt aus den Aktionen wieder. */
            if (strcmp(want, "null") != 0 && rng_below(&human, 64) == 0) {
                char *stand = export_stand();
                CHECK(ok(api_new_game("{\"spieler\":3,\"seed\":1,\"stufen\":\"leicht\"}")));
                CHECK(ok(api_import(stand)));
                object_field(api_state(), "wolke", got, sizeof got);
                bad += strcmp(got, want) != 0;
                cases[5]++;
                free(stand);
            }
        } while (step(&human));
    }
    printf("    %d Partien: Wolke beim Menschen %ld, beim Bot %ld, mit Jongleur im selben Stich %ld, Jongleur in anderem Stich %ld, "
           "mit Bombe %ld, nach Import %ld; %ld Fehler\n", games, cases[0], cases[1], cases[2], cases[3], cases[4], cases[5], bad);
    CHECK_EQ_INT(bad, 0);
    for (int i = 0; i < 6; i++) CHECK(cases[i] > 0);
}

int main(void) {
    RUN(levels_with_nets_need_the_models);
    RUN(import_of_levels_with_nets_needs_the_models);
    RUN(new_game_rejects_unknown_presets_and_variants);
    RUN(new_game_checks_the_configuration);
    RUN(full_games_with_a_random_human_reveal_no_hidden_cards);
    RUN(same_seed_gives_the_same_game_and_events_since_are_consistent);
    RUN(legal_lists_types_texts_and_the_blocked_bid);
    RUN(sha256_matches_the_known_value);
    RUN(thinking_time_of_the_hard_level_is_bounded);
    RUN(bot_moves_in_slices_equal_bot_step_with_a_fixed_number_of_worlds);
    RUN(hurry_ends_a_timed_search_early);
    RUN(import_rejects_manipulated_saves);
    RUN(size_of_a_save_after_a_long_game);
    RUN(import_does_not_recompute_bot_moves);
    RUN(export_and_import_continue_the_game_exactly);
    RUN(state_and_round_results_match_the_events);
    RUN(cloud_changes_reach_state_events_and_scoring);
    return test_report();
}
