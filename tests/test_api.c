/* Browser-Schnittstelle (wasm/api.c, wasm/PROTOKOLL.md P-01 … P-08, P-10). */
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

int main(void) {
    RUN(levels_with_nets_need_the_models);
    RUN(new_game_rejects_unknown_presets_and_variants);
    RUN(new_game_checks_the_configuration);
    RUN(full_games_with_a_random_human_reveal_no_hidden_cards);
    RUN(same_seed_gives_the_same_game_and_events_since_are_consistent);
    RUN(legal_lists_types_texts_and_the_blocked_bid);
    RUN(sha256_matches_the_known_value);
    RUN(thinking_time_of_the_hard_level_is_bounded);
    return test_report();
}
