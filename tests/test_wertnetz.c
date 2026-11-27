/* Wertnetz (W-03 … W-07, M-03): Modelltypen, dünne Vorwärtsrechnung, Integration in die Suche (Regression ohne Wertnetz, Legalität
 * und Determinismus in allen acht Entscheidungsarten), Modelle aus dem Speicher. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdlib.h>

#include "bots/bot.h"
#include "bots/netmodel.h"
#include "bots/search.h"
#include "bots/wertmodel.h"
#include "core/fsutil.h"
#include "features/features.h"
#include "info_helpers.h"
#include "nn/net.h"
#include "net_fuzz_core.h"
#include "search_fuzz_core.h"

#define WMODEL "build/test-wert/wert.wznn"
#define PMODEL "build/test-wert/policy.wznn"

static Net *make_wert(const char *arch, uint64_t seed) {
    NetArch a;
    CHECK(net_arch_parse_wert(&a, FULL_FEATURE_DIM, arch));
    Net *n = net_create(&a, seed);
    CHECK(n != NULL);
    /* Köpfe größer als beim Start, damit die Bewertungen sich unterscheiden */
    for (int l = a.nh; l < n->nlayers; l++) {
        size_t cnt = (size_t)n->layer[l].in * (size_t)n->layer[l].out;
        for (size_t k = 0; k < cnt; k++) n->params[n->layer[l].woff + k] *= 40.0f;
    }
    return n;
}

static void ensure_models(void) {
    static bool done;
    if (done) return;
    fs_mkdirs("build/test-wert");
    char err[200];
    Net *w = make_wert("24,16", 77);
    w->meta.generation = 3;
    CHECK(net_save(w, WMODEL, false, err, sizeof err));
    net_free(w);
    CHECK(netfuzz_make_model(PMODEL, 4711, "24,16"));
    done = true;
}

TEST(model_types_are_stored_and_wrong_types_give_clear_errors, "W-03") {
    ensure_models();
    char err[300];
    /* Wertnetz lädt als Wertnetz, Typ und Gewichte bleiben erhalten */
    Net *w = net_load_wert(WMODEL, NULL, err, sizeof err);
    CHECK(w != NULL);
    CHECK_EQ_INT(w->arch.kind, NET_KIND_WERT);
    CHECK_EQ_INT(w->arch.in_dim, FULL_FEATURE_DIM);
    CHECK_EQ_INT(w->layer[w->arch.nh].out, 0);   /* kein Policy-Kopf */
    NetArch pa;
    NetMeta pm;
    CHECK(net_peek(WMODEL, &pa, &pm, err, sizeof err));
    CHECK_EQ_INT(pa.kind, NET_KIND_WERT);
    CHECK_EQ_INT((int)pm.generation, 3);
    net_free(w);
    /* Wertnetz als Policy-Modell: klare Meldung (net_load, netz-Bot, Prior) */
    err[0] = 0;
    CHECK(net_load(WMODEL, NULL, err, sizeof err) == NULL);
    CHECK(strstr(err, "Wertnetz") != NULL && strstr(err, "kein Policy-Modell") != NULL);
    CHECK(netmodel_get(WMODEL, err, sizeof err) == NULL);
    CHECK(strstr(err, "Wertnetz") != NULL);
    SearchParams sp = search_params_default();
    CHECK(!search_params_apply(&sp, "prior=" WMODEL, err, sizeof err));
    CHECK(strstr(err, "Wertnetz") != NULL);
    SeatBot sb;
    CHECK(!bot_create("netz:modell=" WMODEL, BOT_FOR_VERGLEICH, &sb, err, sizeof err));
    CHECK(strstr(err, "Wertnetz") != NULL);
    CHECK(!bot_create("such:samples=8,wert=" PMODEL, BOT_FOR_VERGLEICH, &sb, err, sizeof err));
    CHECK(strstr(err, "kein Wertnetz") != NULL);
    /* Policy-Modell als Wertnetz: klare Meldung */
    CHECK(net_load_wert(PMODEL, NULL, err, sizeof err) == NULL);
    CHECK(strstr(err, "Policy-Modell") != NULL && strstr(err, "kein Wertnetz") != NULL);
    CHECK(wertmodel_get(PMODEL, err, sizeof err) == NULL);
    CHECK(strstr(err, "Policy-Modell") != NULL);
    CHECK(!search_params_apply(&sp, "wert=" PMODEL, err, sizeof err));
    CHECK(strstr(err, "kein Wertnetz") != NULL);
    /* richtig herum geht es */
    CHECK(search_params_apply(&sp, "wert=" WMODEL ",wert_k=2,wert_rest=3", err, sizeof err));
    CHECK(sp.wert_model != NULL && sp.wert_k == 2 && sp.wert_rest == 3);
    char desc[200];
    search_describe(&sp, desc, sizeof desc);
    CHECK(strstr(desc, "Wert wert k=2") != NULL);
    CHECK(search_params_apply(&sp, "wert_k=ende", err, sizeof err) && sp.wert_k == SEARCH_WERT_ENDE);
    CHECK(search_params_apply(&sp, "wert=aus", err, sizeof err) && sp.wert_model == NULL);
    CHECK(!search_params_apply(&sp, "wert_k=-1", err, sizeof err));
}

TEST(sparse_forward_matches_dense_and_does_not_depend_on_the_batch, "W-04") {
    Net *n = make_wert("32,16", 5);
    CHECK(net_reserve(n, 16));
    Net *c = net_clone_infer(n, 16);
    CHECK(c != NULL);
    enum { B = 13 };
    static float x[B * FULL_FEATURE_DIM];
    Rng rng;
    rng_seed(&rng, 3);
    RuleConfig cfg = rule_config_default(4);
    RoundState s;
    CHECK(round_init(&s, &cfg, 5, 0, &rng) == SETUP_OK);
    for (int i = 0; i < B; i++) {
        features_encode_full(&s, i % 4, x + (size_t)i * FULL_FEATURE_DIM);
        if (!round_is_over(&s)) round_apply(&s, random_policy(&s, &rng));
    }
    net_forward(n, x, B);
    float dense[B], sparse[B], one[B];
    for (int i = 0; i < B; i++) dense[i] = n->value[i];
    net_forward_sparse(c, x, B);
    for (int i = 0; i < B; i++) sparse[i] = c->value[i];
    for (int i = 0; i < B; i++) {
        net_forward_sparse(c, x + (size_t)i * FULL_FEATURE_DIM, 1);
        one[i] = c->value[0];
    }
    for (int i = 0; i < B; i++) {
        CHECK(fabsf(dense[i] - sparse[i]) <= 1e-4f * (1.0f + fabsf(dense[i])));
        CHECK(sparse[i] == one[i]);   /* bitgleich für jede Batchgröße */
    }
    net_free(c);
    net_free(n);
}

static SearchResult *decide(const SearchParams *p, const InfoState *is) {
    SearchResult *r = malloc(sizeof *r);
    CHECK(search_decide(p, is, r));
    return r;
}

static bool same_result(const SearchResult *a, const SearchResult *b) {
    if (a->n != b->n || a->best != b->best || a->worlds != b->worlds) return false;
    for (int i = 0; i < a->n; i++) {
        if (a->act[i].mean != b->act[i].mean || a->act[i].se != b->act[i].se || a->act[i].worlds != b->act[i].worlds || a->rank[i] != b->rank[i])
            return false;
        for (int k = 0; k <= MAX_ROUND_CARDS; k++)
            if (a->act[i].tricks[k] != b->act[i].tricks[k]) return false;
    }
    return true;
}

TEST(wert_k_until_round_end_equals_search_without_wertnetz, "W-06") {
    ensure_models();
    char err[300];
    const WertModel *m = wertmodel_get(WMODEL, err, sizeof err);
    CHECK(m != NULL);
    RoundState s;
    InfoState is[MAX_PLAYERS];
    start(&s, is, 4, 3, 5, "W b4 r7 g2 y9 | b1 b2 b3 r1 r2 | r3 r4 g5 g6 y1 | y2 y3 y4 g7 g8", "y5");
    for (int phase = 0; phase < 2; phase++) {
        if (phase == 1) steps(&s, is, "1 1 0 1");
        const InfoState *view = &is[s.current];
        for (int obj = 0; obj < 2; obj++) {
            SearchParams p0 = search_params_default();
            p0.samples = 64;
            p0.threads = 1;
            p0.seed = 4242;
            p0.objective = obj ? SEARCH_RELATIVE : SEARCH_OWN;
            SearchResult *base = decide(&p0, view);
            SearchParams pw = p0;
            pw.wert_model = m;
            pw.wert_k = SEARCH_WERT_ENDE;
            SearchResult *rw = decide(&pw, view);
            CHECK(same_result(base, rw));   /* bitgleich */
            /* mit Wertnetz (wert_k = 0): andere Werte, aber legal, Verteilung summiert sich auf 1 */
            pw.wert_k = 0;
            pw.wert_rest = 1;
            pw.wert_phases = SEARCH_PHASE_ALL;
            SearchResult *r0 = decide(&pw, view);
            bool differs = false;
            for (int i = 0; i < r0->n; i++) differs |= r0->act[i].mean != base->act[i].mean;
            CHECK(differs);
            if (r0->has_tricks)
                for (int i = 0; i < r0->n; i++) {
                    double sum = 0;
                    for (int k = 0; k <= MAX_ROUND_CARDS; k++) sum += r0->act[i].tricks[k];
                    CHECK(fabs(sum - 1.0) < 1e-3);
                }
            free(base); free(rw); free(r0);
        }
    }
}

TEST(wertnetz_search_is_legal_and_thread_independent_in_all_eight_decision_kinds, "W-07/S-10/S-11") {
    ensure_models();
    char err[300];
    g_searchfuzz_wert = wertmodel_get(WMODEL, err, sizeof err);
    CHECK(g_searchfuzz_wert != NULL);
    SearchFuzzStats st;
    int failed = searchfuzz_run((uint64_t)test_n(800, 60), 777, 4, (int)test_n(5, 4), 12, 1, stdout, &st);
    g_searchfuzz_wert = NULL;
    CHECK_EQ_INT(failed, 0);
    printf("    %" PRIu64 " Runden, %" PRIu64 " Suchen; Arten:", st.rounds, st.decisions);
    for (int k = 0; k < 8; k++) printf(" %s %" PRIu64 ";", SEARCHFUZZ_KINDS[k], st.kind[k]);
    printf("\n");
    CHECK(st.kind[0] > 0 && st.kind[1] > 0);
    if (test_full()) for (int k = 0; k < 8; k++) CHECK(st.kind[k] > 0);
}

static uint8_t *slurp(const char *path, size_t *len) {
    long long sz = fs_file_size(path);
    FILE *f = fopen(path, "rb");
    uint8_t *buf = sz > 0 ? malloc((size_t)sz) : NULL;
    bool ok = f && buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz;
    if (f) fclose(f);
    if (!ok) { free(buf); return NULL; }
    *len = (size_t)sz;
    return buf;
}

TEST(models_from_memory_play_like_models_from_files_and_never_read_the_index, "M-03") {
    ensure_models();
    char err[300];
    size_t plen = 0, wlen = 0;
    uint8_t *pbuf = slurp(PMODEL, &plen), *wbuf = slurp(WMODEL, &wlen);
    CHECK(pbuf && wbuf);
    NetModel *pm = netmodel_from_mem(pbuf, plen, "policy", err, sizeof err);
    WertModel *wm = wertmodel_from_mem(wbuf, wlen, "wert", err, sizeof err);
    CHECK(pm && wm);
    CHECK(pm->generation == 7 && wm->generation == 3);
    CHECK(strcmp(pm->arch, "24-16") == 0 && strcmp(wm->arch, "24-16") == 0);

    /* falscher Typ, abgeschnitten, kaputt: klare Meldung, kein Absturz */
    CHECK(netmodel_from_mem(wbuf, wlen, "w", err, sizeof err) == NULL && strstr(err, "Wertnetz"));
    CHECK(wertmodel_from_mem(pbuf, plen, "p", err, sizeof err) == NULL && strstr(err, "Policy"));
    CHECK(netmodel_from_mem(pbuf, plen / 2, "halb", err, sizeof err) == NULL && strstr(err, "halb"));
    CHECK(netmodel_from_mem(NULL, 0, "leer", err, sizeof err) == NULL);
    pbuf[plen / 2] ^= 0x40;
    CHECK(netmodel_from_mem(pbuf, plen, "kaputt", err, sizeof err) == NULL && strstr(err, "Prüfsumme"));
    pbuf[plen / 2] ^= 0x40;

    /* Der Modell-Index ist leer (WIZARD_MODELLE): bot_create findet kein Standardmodell, bot_create_with braucht keines. */
    SeatBot b;
    CHECK(!bot_create("netz", BOT_FOR_SOLO, &b, err, sizeof err));
    BotModels none = {NULL, NULL}, both = {pm, wm};
    CHECK(!bot_create_with("netz", BOT_FOR_SOLO, &none, &b, err, sizeof err) && strstr(err, "Modell"));
    CHECK(bot_create_with("netz", BOT_FOR_SOLO, &both, &b, err, sizeof err) && b.bot.model == pm);
    SeatBot s;
    CHECK(bot_create_with("such", BOT_FOR_SOLO, &both, &s, err, sizeof err));
    CHECK(s.bot.sp.prior_model == pm && s.bot.sp.wert_model == wm && s.bot.sp.prior_k == 4 && fabs(s.bot.sp.prior_mass - 0.9) < 1e-12);
    CHECK(bot_create_with("such", BOT_FOR_VERGLEICH, &both, &s, err, sizeof err) && !s.bot.sp.prior_model && !s.bot.sp.wert_model);
    CHECK(bot_create_with("such", BOT_FOR_SOLO, &none, &s, err, sizeof err) && !s.bot.sp.prior_model && !s.bot.sp.wert_model);

    /* gleiche Entscheidungen wie mit den Modellen aus den Dateien (feste Weltenzahl) */
    const NetModel *pf = netmodel_get(PMODEL, err, sizeof err);
    const WertModel *wf = wertmodel_get(WMODEL, err, sizeof err);
    CHECK(pf && wf);
    RoundState st;
    InfoState is[MAX_PLAYERS];
    start(&st, is, 4, 3, 5, "W b4 r7 g2 y9 | b1 b2 b3 r1 r2 | r3 r4 g5 g6 y1 | y2 y3 y4 g7 g8", "y5");
    for (int phase = 0; phase < 2; phase++) {
        if (phase == 1) steps(&st, is, "1 1 0 1");
        const InfoState *view = &is[st.current];
        SearchParams p = search_params_default();
        p.samples = 48;
        p.threads = 1;
        p.seed = 99;
        p.prior_model = pf;
        p.wert_model = wf;
        p.wert_k = 0;
        p.wert_rest = 1;
        p.wert_phases = SEARCH_PHASE_ALL;
        SearchResult *rf = decide(&p, view);
        p.prior_model = pm;
        p.wert_model = wm;
        SearchResult *rm = decide(&p, view);
        CHECK(same_result(rf, rm));
        free(rf);
        free(rm);
        Action legal[MAX_LEGAL_ACTIONS];
        int n = infostate_legal_own_actions(view, legal);
        float a[MAX_LEGAL_ACTIONS], c[MAX_LEGAL_ACTIONS];
        CHECK(netmodel_policy(pf, view, legal, n, a, NULL) && netmodel_policy(pm, view, legal, n, c, NULL));
        CHECK(memcmp(a, c, sizeof(float) * (size_t)n) == 0);
    }
    netmodel_free(pm);
    wertmodel_free(wm);
    free(pbuf);
    free(wbuf);
}

int main(void) {
    RUN(model_types_are_stored_and_wrong_types_give_clear_errors);
    RUN(sparse_forward_matches_dense_and_does_not_depend_on_the_batch);
    RUN(wert_k_until_round_end_equals_search_without_wertnetz);
    RUN(wertnetz_search_is_legal_and_thread_independent_in_all_eight_decision_kinds);
    RUN(models_from_memory_play_like_models_from_files_and_never_read_the_index);
    return test_report();
}
