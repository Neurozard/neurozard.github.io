/* Netz-Bot und Policy-Prior (B-12, S-50 … S-53). */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdlib.h>

#include "bots/bot.h"
#include "bots/netmodel.h"
#include "bots/search.h"
#include "core/fsutil.h"
#include "info_helpers.h"
#include "net_fuzz_core.h"

#define MODEL "build/test-netbot/model.wznn"

static void ensure_model(void) {
    static bool done;
    if (done) return;
    fs_mkdirs("build/test-netbot");
    CHECK(netfuzz_make_model(MODEL, 4711, "48,32"));
    done = true;
}

TEST(net_bot_chooses_legal_actions_in_all_eight_decision_kinds, "B-12") {
    ensure_model();
    NetFuzzStats st;
    int failed = netfuzz_run((uint64_t)test_n(250, 10), 2024, MODEL, (int)test_n(4, 1), 1, stdout, &st);
    CHECK_EQ_INT(failed, 0);
    printf("    %" PRIu64 " Runden, %" PRIu64 " Netz-Entscheidungen, %" PRIu64 " Suchen mit Prior (%" PRIu64 " Aktionen gekürzt); Arten:", st.rounds,
           st.net_decisions, st.prior_searches, st.pruned);
    for (int k = 0; k < 8; k++) printf(" %" PRIu64 ";", st.kind[k]);
    printf("\n");
    CHECK(st.net_decisions > (uint64_t)test_n(700, 150));
    CHECK(st.kind[0] > 0 && st.kind[1] > 0);
    if (test_full()) for (int k = 0; k < 8; k++) CHECK(st.kind[k] > 0);   /* alle acht Entscheidungsarten kamen vor */
    CHECK(st.prior_searches > 0);
}

TEST(net_bot_is_deterministic_for_equal_model_and_seed_and_sampling_follows_the_policy, "B-12") {
    ensure_model();
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 4, 3, 5, "W b4 r7 g2 y9 | b1 b2 b3 r1 r2 | r3 r4 g5 g6 y1 | y2 y3 y4 g7 g8", "y5");
    steps(&s, is, "1 1 0 1");   /* Ansagen */
    char err[300];
    SeatBot best, drawn;
    CHECK(bot_create("netz:modell=" MODEL, BOT_FOR_ARENA, &best, err, sizeof err));
    CHECK(bot_create("netz:modell=" MODEL ",temp=1", BOT_FOR_ARENA, &drawn, err, sizeof err));
    const InfoState *view = &is[s.current];
    Action legal[MAX_LEGAL_ACTIONS];
    int n = infostate_legal_own_actions(view, legal);
    CHECK(n > 3);
    float p[MAX_LEGAL_ACTIONS];
    CHECK(netmodel_policy(best.bot.model, view, legal, n, p, NULL));
    double sum = 0;
    int arg = 0;
    for (int i = 0; i < n; i++) { sum += p[i]; if (p[i] > p[arg]) arg = i; }
    CHECK(fabs(sum - 1.0) < 1e-4);
    Rng r1, r2;
    rng_seed(&r1, 5);
    rng_seed(&r2, 5);
    Action a1 = best.bot.choose(&best.bot, view, &r1);
    CHECK(action_equal(a1, legal[arg]));   /* temp = 0: die Aktion mit der höchsten Wahrscheinlichkeit */
    CHECK(action_equal(a1, best.bot.choose(&best.bot, view, &r2)));
    /* Gezogen: gleicher Seed ⇒ gleiche Folge; die Häufigkeiten folgen der Policy */
    int count[MAX_LEGAL_ACTIONS] = {0}, N = (int)test_n(4000, 400);
    rng_seed(&r1, 9);
    rng_seed(&r2, 9);
    for (int k = 0; k < N; k++) {
        Action x = drawn.bot.choose(&drawn.bot, view, &r1), y = drawn.bot.choose(&drawn.bot, view, &r2);
        CHECK(action_equal(x, y));
        for (int i = 0; i < n; i++) if (action_equal(x, legal[i])) count[i]++;
    }
    for (int i = 0; i < n; i++) CHECK(fabs((double)count[i] / N - (double)p[i]) < 0.12);
}


static SearchParams sparams(int samples) {
    SearchParams p = search_params_default();
    p.samples = samples;
    p.threads = 1;
    p.seed = 12345;
    return p;
}

static SearchResult *decide(const SearchParams *p, const InfoState *is) {
    SearchResult *r = malloc(sizeof *r);
    CHECK(search_decide(p, is, r));
    return r;
}

static bool same_result(const SearchResult *a, const SearchResult *b) {
    if (a->n != b->n || a->best != b->best || a->worlds != b->worlds) return false;
    for (int i = 0; i < a->n; i++)
        if (a->act[i].mean != b->act[i].mean || a->act[i].se != b->act[i].se || a->act[i].worlds != b->act[i].worlds || a->rank[i] != b->rank[i])
            return false;
    return true;
}

TEST(prior_with_all_candidates_equals_search_without_prior, "S-50") {
    ensure_model();
    char err[200];
    const NetModel *m = netmodel_get(MODEL, err, sizeof err);
    CHECK(m != NULL);
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 4, 3, 5, "W b4 r7 g2 y9 | b1 b2 b3 r1 r2 | r3 r4 g5 g6 y1 | y2 y3 y4 g7 g8", "y5");
    for (int phase = 0; phase < 2; phase++) {
        if (phase == 1) steps(&s, is, "1 1 0 1");
        const InfoState *view = &is[s.current];
        for (int race = 0; race < 2; race++) {
            SearchParams p0 = sparams(80);
            if (race == 0) p0.race_z = 0;
            SearchResult *base = decide(&p0, view);
            SearchParams pa = p0;   /* Kandidaten kürzen mit k = alle */
            pa.prior_model = m;
            pa.prior_k = SEARCH_PRIOR_ALL;
            SearchResult *ra = decide(&pa, view);
            CHECK(ra->has_prior);
            CHECK_EQ_INT(ra->excluded, 0);
            CHECK(same_result(base, ra));   /* bitgleich, nicht nur ungefähr */
            for (int i = 0; i < base->n; i++) CHECK(base->act[i].tricks[1] == ra->act[i].tricks[1] && base->act[i].gap == ra->act[i].gap);
            free(base); free(ra);
        }
    }
}

TEST(prior_pruning_keeps_a_legal_candidate_and_respects_k_and_mass, "S-51") {
    ensure_model();
    char err[200];
    const NetModel *m = netmodel_get(MODEL, err, sizeof err);
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 4, 3, 5, "W b4 r7 g2 y9 | b1 b2 b3 r1 r2 | r3 r4 g5 g6 y1 | y2 y3 y4 g7 g8", "y5");
    steps(&s, is, "1 1 0 1");   /* Karte ausspielen: 5 Aktionen */
    const InfoState *view = &is[s.current];
    for (int k = 1; k <= 5; k++)
        for (int mi = 0; mi <= 10; mi += 5) {
            SearchParams p = sparams(40);
            p.prior_model = m;
            p.prior_k = k;
            p.prior_mass = mi / 10.0;
            p.race_z = 0;
            SearchResult *r = decide(&p, view);
            int evaluated = 0, nlegal = r->n;
            double mass = 0;
            for (int i = 0; i < r->n; i++) {
                evaluated += r->act[i].worlds > 0;
                if (r->act[i].worlds > 0) mass += r->prior_p[i];
            }
            CHECK(evaluated >= 1);                               /* mindestens eine Aktion */
            CHECK(evaluated >= k || evaluated == nlegal);        /* mindestens k Aktionen */
            CHECK(mass >= p.prior_mass - 1e-5);                  /* mindestens die verlangte Prior-Masse */
            CHECK_EQ_INT(evaluated + r->excluded, nlegal);
            CHECK(r->act[r->best].worlds == 40);
            CHECK(round_is_legal(&s, r->act[r->best].action));
            /* die durchgerechneten sind die mit dem größten Prior */
            double min_in = 2, max_out = -1;
            for (int i = 0; i < r->n; i++) {
                if (r->act[i].worlds > 0) { if (r->prior_p[i] < min_in) min_in = r->prior_p[i]; }
                else if (r->prior_p[i] > max_out) max_out = r->prior_p[i];
            }
            CHECK(max_out <= min_in + 1e-7);
            free(r);
        }
    /* k = 1 mit Masse 0: genau die Aktion mit dem größten Prior, ohne Suche entschieden (alle Welten laufen aber trotzdem) */
    SearchParams p = sparams(24);
    p.prior_model = m;
    p.prior_k = 1;
    p.prior_mass = 0;
    SearchResult *r = decide(&p, view);
    int arg = 0;
    for (int i = 1; i < r->n; i++) if (r->prior_p[i] > r->prior_p[arg]) arg = i;
    CHECK_EQ_INT(r->best, arg);
    CHECK_EQ_INT(r->excluded, r->n - 1);
    free(r);
}

TEST(prior_options_parse_and_describe, "S-53") {
    ensure_model();
    char err[300];
    SearchParams p = search_params_default();
    CHECK(search_params_apply(&p, "samples=100,prior=" MODEL ",k=3,masse=0.8", err, sizeof err));
    CHECK(p.prior_model != NULL);
    CHECK_EQ_INT(p.prior_k, 3);
    CHECK(p.prior_mass == 0.8);
    CHECK(search_params_apply(&p, "k=alle", err, sizeof err));
    CHECK_EQ_INT(p.prior_k, SEARCH_PRIOR_ALL);
    /* eine Zahl bleibt der alte Bonus für die Aktion der Rollout-Politik */
    SearchParams q = search_params_default();
    CHECK(search_params_apply(&q, "prior=1.5", err, sizeof err));
    CHECK(q.prior_bonus == 1.5 && q.prior_model == NULL);
    SearchParams bad = search_params_default();
    CHECK(!search_params_apply(&bad, "prior-modus=welten", err, sizeof err));   /* in 6b entfernt */
    CHECK(!search_params_apply(&bad, "exp=0.5", err, sizeof err));
    CHECK(!search_params_apply(&bad, "boden=0.2", err, sizeof err));
    CHECK(!search_params_apply(&bad, "k=0", err, sizeof err));
    CHECK(!search_params_apply(&bad, "k=99", err, sizeof err));
    CHECK(!search_params_apply(&bad, "masse=2", err, sizeof err));
    char d[100];
    p.prior_k = 4;
    search_describe(&p, d, sizeof d);
    CHECK(strstr(d, "Prior: Top-4") != NULL);
    /* über die Registry */
    SeatBot b;
    CHECK(bot_create("such:samples=50,prior=" MODEL ",k=2", BOT_FOR_ARENA, &b, err, sizeof err));
    CHECK(strstr(bot_detail(&b.bot), "Prior: Top-2") != NULL);
    char label[60];
    bot_label(&b.bot, label, sizeof label);
    CHECK(strstr(label, "+Prior") != NULL);
}

int main(void) {
    RUN(net_bot_chooses_legal_actions_in_all_eight_decision_kinds);
    RUN(net_bot_is_deterministic_for_equal_model_and_seed_and_sampling_follows_the_policy);
    RUN(prior_with_all_candidates_equals_search_without_prior);
    RUN(prior_pruning_keeps_a_legal_candidate_and_respects_k_and_mass);
    RUN(prior_options_parse_and_describe);
    return test_report();
}
