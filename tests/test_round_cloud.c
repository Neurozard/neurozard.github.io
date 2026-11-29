/* Wolke im Zusammenspiel mit den anderen Sonderkarten (R-19 … R-29), Etappe W5.
 *
 * Gemeldet war: Gewinnt jemand den Wolke-Stich, ändere sich die Ansage manchmal nicht, etwa mit einem Jongleur in
 * derselben Runde. Die Szenarien unten spielen jede Kombination bis zur Abrechnung durch und prüfen die geänderte Ansage in den
 * Punkten (R-28, R-29). Die Invariante am Ende prüft dasselbe über Zufallspartien, mit einer Prüfsumme, die nativ und unter
 * WebAssembly gleich sein muss.
 *
 * Notation: Hände P0 | P1 | P2 | P3, Geber 0, also Ansage und erster Stich ab P1. Trumpfkarte b7: Blau ist Trumpf. */
#include "core/sha256.h"
#include "core/sim.h"
#include "helpers.h"

/* Erwartete Prüfsummen (erste 16 Hex-Ziffern) der Invariante nach den ersten 1000, 5000 und 20000 Partien. make test spielt
 * 1000 Partien, make check 20000 und prüft dabei auch den Stand nach 5000 (dieselben Partien). */
static const struct { long games; const char *sha; } CLOUD_SHA[] = {
    {1000, "dc924beea8c6ab07"},
    {5000, "103bb3c3077f3ee4"},
    {20000, "c0c16f205d0e539d"},
};

/* Rundenpunkte aller Spieler, als Text „p0 p1 p2 p3“ erwartet. */
static void check_scores(const RoundState *s, const char *want) {
    CHECK(round_is_over(s));
    int sc[MAX_PLAYERS];
    round_scores(s, sc);
    char got[64] = "";
    for (int p = 0; p < s->cfg.players; p++)
        snprintf(got + strlen(got), sizeof got - strlen(got), "%s%d", p ? " " : "", sc[p]);
    test_checks_total++;
    if (strcmp(got, want) != 0) TEST_FAIL_AT("Punkte \"%s\", erwartet \"%s\"", got, want);
}

/* Runde 1, vier Spieler, alle sagen 0 an; P1 eröffnet mit der Wolke (Gelb). `p0`, `p2`, `p3`: die anderen Karten. */
static void one_trick(RoundState *s, const char *hands, const char *plays) {
    setup_round(s, cfg_std(), 4, 0, 1, hands, "b7");
    acts(s, "0 0 0 0");
    acts(s, plays);
}

/* Wer den Wolke-Stich gewinnt, muss ändern; bei Ansage 0 nur +1. Danach ist die Runde vorbei. */
static void expect_adjust(RoundState *s, int winner) {
    CHECK_EQ_INT(s->phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s->current, winner);
    CHECK_LEGAL(s, "+1");
    CHECK_ILLEGAL(s, "-1");
    act(s, "+1");
    CHECK_EQ_INT(s->bids[winner], 1);
}

TEST(cloud_with_dragon, "R-20/R-27") {
    RoundState s;
    one_trick(&s, "g1 | WO | D | y3", "WO:y D y3 g1");
    expect_adjust(&s, 2);   /* der Drache gewinnt, sein Spieler ändert */
    check_scores(&s, "20 20 30 20");
}

TEST(cloud_with_dragon_and_fairy, "R-19/R-27") {
    RoundState s;
    one_trick(&s, "F | WO | D | y3", "WO:y D y3 F");
    expect_adjust(&s, 0);   /* die Fee schlägt den Drachen */
    check_scores(&s, "30 20 20 20");
}

TEST(cloud_with_fairy_only, "R-24/R-27") {
    RoundState s;
    one_trick(&s, "F | WO | y3 | y8", "WO:y y3 y8 F");
    expect_adjust(&s, 1);   /* Fee ohne Drachen ist narrenartig: die Wolke (9¾) gewinnt */
    check_scores(&s, "20 30 20 20");
}

TEST(cloud_with_wizard, "R-21/R-27") {
    RoundState s;
    one_trick(&s, "W | WO | y3 | y8", "WO:y y3 y8 W");
    expect_adjust(&s, 0);
    check_scores(&s, "30 20 20 20");
}

TEST(cloud_with_jester, "R-23/R-27") {
    RoundState s;
    one_trick(&s, "N | WO | y3 | y8", "WO:y y3 y8 N");
    expect_adjust(&s, 1);
    check_scores(&s, "20 30 20 20");
}

TEST(cloud_with_shapeshifter_both_sides, "R-18/R-27") {
    RoundState s;
    one_trick(&s, "GW | WO | y3 | y8", "WO:y y3 y8 GW:W");
    expect_adjust(&s, 0);   /* als Zauberer gewinnt er */
    check_scores(&s, "30 20 20 20");
    one_trick(&s, "GW | WO | y3 | y8", "WO:y y3 y8 GW:N");
    expect_adjust(&s, 1);   /* als Narr gewinnt die Wolke */
    check_scores(&s, "20 30 20 20");
}

TEST(cloud_beaten_by_trump, "R-22/R-27/O-02") {
    RoundState s;
    one_trick(&s, "b2 | WO | y3 | y8", "WO:y y3 y8 b2");
    expect_adjust(&s, 0);   /* Trumpf 2 schlägt die Wolke in Gelb; der Gewinner ändert, nicht der Wolke-Spieler */
    CHECK_EQ_INT(s.bids[1], 0);
    check_scores(&s, "30 20 20 20");
}

TEST(cloud_with_bomb_whole_round, "R-25/R-27") {
    RoundState s;
    one_trick(&s, "B | WO | y3 | y8", "WO:y y3 y8 B");
    CHECK(round_is_over(&s));   /* keine Änderung: der Stich zählt für niemanden */
    for (int p = 0; p < 4; p++) CHECK_EQ_INT(s.bids[p], 0);
    check_scores(&s, "20 20 20 20");
}

/* Jongleur und Wolke im selben Stich, der Jongleur gewinnt als Trumpf: erst die Weitergabe, dann ändert der Jongleur-Spieler
 * (RULES.md O-05). */
TEST(cloud_with_juggler_juggler_wins, "R-26/R-27/O-05") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | WO r1 | JO r2 | y3 r5", "b7");
    acts(&s, "0 0 0 0");
    acts(&s, "WO:y JO:b y3 g1");   /* Jongleur in Blau (Trumpf) schlägt die Wolke in Gelb */
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    CHECK_EQ_INT(s.current, 2);
    acts(&s, "r2 r5 g2 r1");       /* Weitergabe ab P2 */
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.current, 2);
    act(&s, "+1");
    CHECK_EQ_INT(s.bids[2], 1);
    CHECK_HAND(&s, 0, "r5");
    CHECK_HAND(&s, 1, "g2");
    CHECK_HAND(&s, 2, "r1");
    CHECK_HAND(&s, 3, "r2");
    acts(&s, "r1 r2 r5 g2");       /* P2 eröffnet, Rot 5 von P0 gewinnt */
    check_scores(&s, "-10 20 30 20");
}

/* Der Jongleur gibt die Wolke weiter; der Empfänger gewinnt damit den letzten Stich und ändert seine Ansage. */
TEST(cloud_passed_by_juggler, "R-26/R-27/Q-03") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 WO | JO r1 | y3 r2 | y8 r5", "b7");
    acts(&s, "0 0 0 0");
    acts(&s, "JO:y y3 y8 g1");     /* Gelb 8 schlägt den Jongleur (7½) → P3 */
    CHECK_EQ_INT(s.phase, PHASE_JUGGLER_PASS);
    acts(&s, "r5 WO r1 r2");       /* Weitergabe ab P3; P0 gibt die Wolke an P1 */
    CHECK_HAND(&s, 1, "WO");
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
    acts(&s, "r2 r5 WO:r r1");     /* Wolke in Rot (9¾) schlägt Rot 5 */
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.current, 1);
    act(&s, "+1");
    check_scores(&s, "20 30 20 -10");
}

/* Erst die Wolke, im späteren Stich der Jongleur: die geänderte Ansage bleibt und zählt. */
TEST(cloud_then_juggler_later, "R-26/R-27/R-29") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | WO JO | y3 r2 | y8 r5", "b7");
    acts(&s, "0 0 0 0");
    acts(&s, "WO:y y3 y8 g1");
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    act(&s, "+1");
    acts(&s, "JO:r r2 r5 g2");     /* Jongleur 7½ schlägt Rot 5; letzter Stich: keine Weitergabe */
    CHECK_EQ_INT(s.bids[1], 1);
    check_scores(&s, "20 -10 20 20");   /* 2 Stiche bei Ansage 1 (ohne Änderung wären es −20) */
}

TEST(bomb_earlier_then_cloud, "R-25/R-27") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "B g1 | y5 WO | y3 r2 | y8 r5", "b7");
    acts(&s, "0 0 0 0");
    acts(&s, "y5 y3 y8 B");        /* Bombenstich; Gelb 8 hätte gewonnen → P3 eröffnet */
    CHECK_EQ_INT(s.phase, PHASE_PLAY);
    CHECK_EQ_INT(s.current, 3);
    acts(&s, "r5 g1 WO:r r2");
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.current, 1);
    act(&s, "+1");
    check_scores(&s, "20 30 20 20");
}

/* Die Wolke ist die aufgedeckte Karte und der Werwolf-Besitzer nimmt sie (R-09): Sie ist dann eine normale Handkarte. */
TEST(cloud_taken_by_werewolf, "R-09/R-27/Q-04") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 1, "g1 | WW | y3 | y8", "WO");
    CHECK_EQ_INT(s.phase, PHASE_WEREWOLF_CHOICE);
    CHECK_HAND(&s, 1, "WO");
    act(&s, "r");
    acts(&s, "0 0 0 0");
    acts(&s, "WO:y y3 y8 g1");
    expect_adjust(&s, 1);
    check_scores(&s, "20 30 20 20");
}

/* Ohne Werwolf bleibt eine aufgedeckte Wolke liegen: keine Wolke im Spiel, keine Änderung. */
TEST(cloud_face_up_not_in_play, "R-07/R-27") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 1, "g1 | y5 | y3 | y8", "WO");
    CHECK_EQ_INT(s.phase, PHASE_TRUMP_CHOICE);
    act(&s, "g");
    acts(&s, "0 0 0 0");
    acts(&s, "y5 y3 y8 g1");       /* Grün ist Trumpf */
    check_scores(&s, "-10 20 20 20");
}

/* Ansage r: nur −1, auch nach einer Weitergabe im selben Stich. */
TEST(cloud_with_juggler_bid_r, "R-26/R-27") {
    RoundState s;
    setup_round(&s, cfg_std(), 4, 0, 2, "g1 g2 | WO r1 | JO r2 | y3 r5", "b7");
    acts(&s, "2 0 0 1");           /* P0 als Letzter: Summe 3, die gesperrte 0 ist nicht gewählt */
    acts(&s, "WO:y JO:y y3 g1");   /* Wolke 9¾ gewinnt → P1 mit Ansage 2 = r */
    acts(&s, "r1 r2 r5 g2");       /* Weitergabe ab P1 */
    CHECK_EQ_INT(s.phase, PHASE_CLOUD_ADJUST);
    CHECK_EQ_INT(s.current, 1);
    CHECK_ILLEGAL(&s, "+1");
    act(&s, "-1");
    CHECK_EQ_INT(s.bids[1], 1);
    /* Hände: P0 r5, P1 g2, P2 r1, P3 r2; P1 eröffnet mit Grün 2 und gewinnt (kein Grün, kein Trumpf bei den anderen) */
    acts(&s, "g2 r1 r2 r5");
    check_scores(&s, "-10 -10 20 20");   /* P1: 2 Stiche bei geänderter Ansage 1; P0: 0 bei Ansage 1 */
}

/* Invariante über Zufallspartien (3–6 Spieler, Zufallsbots, InfoState auf allen Plätzen): Wer einen Wolke-Stich ohne
 * Bombe gewinnt, steht als Nächstes (nach einer etwaigen Weitergabe) vor der Wolke-Entscheidung, und am Rundenende liegt genau
 * seine Ansage um genau 1 neben der ursprünglichen; alle anderen sind unverändert. In jeder zehnten Partie sehen auch alle
 * InfoStates (die Sicht der Bots und der Anzeige) dieselbe Ansage. Die Punkte folgen aus der geänderten Ansage
 * (R-28, R-29) und gehen so in den Spielstand ein. Die Prüfsummen über alle Aktionen und Punkte sind nativ und unter
 * WebAssembly dieselben. */
TEST(cloud_invariant_random_games, "R-27/R-28") {
    long games = test_n(20000, 1000), cloud_tricks = 0, adjusts = 0, with_juggler = 0, bombed = 0, bad = 0;
    Sha256 h;
    sha256_init(&h);
    for (long g = 0; g < games; g++) {
        int n = 3 + (int)(g % 4);
        RuleConfig cfg = rule_config_default(n);
        Sim S;
        uint64_t seed = 0x5757000ULL + (uint64_t)g;
        /* InfoStates nur in jeder zehnten Partie (sie kosten den Großteil der Zeit) */
        unsigned tracked = g % 10 == 0 ? (1u << n) - 1 : 0;
        CHECK_EQ_INT(sim_init(&S, &cfg, (int)(g % n), seed, tracked), SETUP_OK);
        Rng rng;
        rng_seed(&rng, seed ^ 0xC10D);
        while (!game_is_over(&S.g)) {
            if (!sim_start_round(&S)) { bad++; break; }
            int8_t start[MAX_PLAYERS] = {0};
            int winner = -1, pending = -1;
            while (!round_is_over(&S.r)) {
                Action legal[MAX_LEGAL_ACTIONS];
                int k = round_legal_actions(&S.r, legal);
                Action a = legal[rng_below(&rng, (uint64_t)k)];
                int phase = S.r.phase, actor = S.r.current;
                if (pending >= 0 && phase != PHASE_JUGGLER_PASS && phase != PHASE_CLOUD_ADJUST) bad++;   /* Wolke übergangen */
                RoundEvent ev;
                if (!sim_step(&S, a, &ev)) bad++;
                uint8_t idx = (uint8_t)action_to_index(a);
                sha256_update(&h, &idx, 1);
                if (phase == PHASE_BIDDING && S.r.phase != PHASE_BIDDING) memcpy(start, S.r.bids, sizeof start);
                if (ev.trick_done && ev.cloud_in_trick) {
                    cloud_tricks++;
                    if (ev.trick_bombed) bombed++;
                    else winner = pending = ev.trick_winner;
                    if (ev.juggler_in_trick) with_juggler++;
                }
                if (phase == PHASE_CLOUD_ADJUST) {
                    adjusts++;
                    if (actor != pending) bad++;
                    pending = -1;
                }
                for (int p = 0; p < n; p++)
                    if ((tracked >> p & 1) && S.info[p].bids[S.r.leader] != S.r.bids[S.r.leader]) bad++;   /* alle sehen dieselbe Ansage */
            }
            if (pending >= 0) bad++;
            int pts[MAX_PLAYERS];
            round_scores(&S.r, pts);
            for (int p = 0; p < n; p++) {
                int d = S.r.bids[p] - start[p], won = S.r.tricks_won[p], bid = S.r.bids[p];
                if ((p == winner) != (d == 1 || d == -1) || d < -1 || d > 1) bad++;
                if (pts[p] != (bid == won ? 20 + 10 * won : -10 * abs(bid - won))) bad++;
            }
            int16_t before[MAX_PLAYERS];
            memcpy(before, S.g.points, sizeof before);
            sim_finish_round(&S);
            for (int p = 0; p < n; p++) {
                if (S.g.points[p] - before[p] != pts[p]) bad++;
                int16_t v = S.g.points[p];
                sha256_update(&h, &v, sizeof v);
            }
        }
        for (size_t i = 0; i < sizeof CLOUD_SHA / sizeof CLOUD_SHA[0]; i++) {
            if (CLOUD_SHA[i].games != g + 1) continue;
            Sha256 kopie = h;
            uint8_t d[32];
            char hex[65];
            sha256_final(&kopie, d);
            sha256_hex(d, hex);
            printf("    Prüfsumme nach %ld Partien: %.16s\n", g + 1, hex);
            test_checks_total++;
            if (strncmp(hex, CLOUD_SHA[i].sha, 16) != 0) TEST_FAIL_AT("Prüfsumme nach %ld Partien %.16s, erwartet %s", g + 1, hex, CLOUD_SHA[i].sha);
        }
    }
    CHECK_EQ_INT(bad, 0);
    CHECK_EQ_INT(adjusts + bombed, cloud_tricks);
    CHECK(with_juggler > 0 && bombed > 0);
    printf("    %ld Partien, %ld Wolke-Stiche (%ld mit Jongleur, %ld mit Bombe), %ld Änderungen\n", games, cloud_tricks, with_juggler,
           bombed, adjusts);
}

int main(void) {
    RUN(cloud_with_dragon);
    RUN(cloud_with_dragon_and_fairy);
    RUN(cloud_with_fairy_only);
    RUN(cloud_with_wizard);
    RUN(cloud_with_jester);
    RUN(cloud_with_shapeshifter_both_sides);
    RUN(cloud_beaten_by_trump);
    RUN(cloud_with_bomb_whole_round);
    RUN(cloud_with_juggler_juggler_wins);
    RUN(cloud_passed_by_juggler);
    RUN(cloud_then_juggler_later);
    RUN(bomb_earlier_then_cloud);
    RUN(cloud_taken_by_werewolf);
    RUN(cloud_face_up_not_in_play);
    RUN(cloud_with_juggler_bid_r);
    RUN(cloud_invariant_random_games);
    return test_report();
}
