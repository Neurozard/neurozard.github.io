#include <math.h>
#include <unistd.h>

#include "core/fsutil.h"
#include "features/features.h"
#include "nn/gemm.h"
#include "nn/net.h"
#include "test.h"

static float frand(Rng *r) { return (float)(rng_double(r) * 2.0 - 1.0); }

/* --- Matrixmultiplikation ---------------------------------------------------------------------------------- */

static void naive_nn(int M, int N, int K, const float *A, int rs, int cs, const float *B, int ldb, double *C) {
    for (int i = 0; i < M; i++)
        for (int j = 0; j < N; j++) {
            double s = 0;
            for (int k = 0; k < K; k++) s += (double)A[(size_t)i * rs + (size_t)k * cs] * (double)B[(size_t)k * ldb + j];
            C[(size_t)i * N + j] = s;
        }
}

TEST(gemm_own_matches_naive_for_odd_shapes, "Z-01") {
    Rng rng;
    rng_seed(&rng, 1);
    int shapes[][3] = {{1, 1, 1}, {1, 169, 70}, {3, 5, 7}, {4, 256, 128}, {5, 300, 130}, {17, 33, 257}, {64, 21, 600}, {130, 70, 33}};
    for (size_t s = 0; s < sizeof shapes / sizeof shapes[0]; s++) {
        int M = shapes[s][0], N = shapes[s][1], K = shapes[s][2];
        float *A = malloc(sizeof(float) * (size_t)M * K), *B = malloc(sizeof(float) * (size_t)K * N);
        float *At = malloc(sizeof(float) * (size_t)M * K), *C = malloc(sizeof(float) * (size_t)M * N);
        double *R = malloc(sizeof(double) * (size_t)M * N);
        for (int i = 0; i < M * K; i++) A[i] = frand(&rng);
        for (int i = 0; i < K * N; i++) B[i] = frand(&rng);
        for (int i = 0; i < M; i++)
            for (int k = 0; k < K; k++) At[(size_t)k * M + i] = A[(size_t)i * K + k];
        double tol = 1e-4 * sqrt((double)K);
        naive_nn(M, N, K, A, K, 1, B, N, R);
        gemm_own_nn(M, N, K, A, K, 1, B, N, C, N, false);
        for (int i = 0; i < M * N; i++) if (fabs(C[i] - R[i]) > tol) { CHECK(0); break; }
        gemm_own_nn(M, N, K, At, 1, M, B, N, C, N, false);   /* A transponiert abgelegt */
        for (int i = 0; i < M * N; i++) if (fabs(C[i] - R[i]) > tol) { CHECK(0); break; }
        gemm_own_nn(M, N, K, A, K, 1, B, N, C, N, true);     /* acc: C = 2·R */
        for (int i = 0; i < M * N; i++) if (fabs(C[i] - 2 * R[i]) > 2 * tol) { CHECK(0); break; }
        /* nt: C = A · Bᵀ mit B als N×K */
        float *Bt = malloc(sizeof(float) * (size_t)N * K);
        for (int k = 0; k < K; k++)
            for (int j = 0; j < N; j++) Bt[(size_t)j * K + k] = B[(size_t)k * N + j];
        gemm_own_nt(M, N, K, A, K, Bt, K, C, N, false);
        for (int i = 0; i < M * N; i++) if (fabs(C[i] - R[i]) > tol) { CHECK(0); break; }
        free(A); free(B); free(At); free(C); free(R); free(Bt);
    }
}

TEST(gemm_own_is_identical_for_every_thread_count, "Z-02") {
    Rng rng;
    rng_seed(&rng, 2);
    int M = 90, N = 150, K = 200;
    float *A = malloc(sizeof(float) * (size_t)M * K), *B = malloc(sizeof(float) * (size_t)K * N);
    float *C1 = malloc(sizeof(float) * (size_t)M * N), *C2 = malloc(sizeof(float) * (size_t)M * N);
    for (int i = 0; i < M * K; i++) A[i] = frand(&rng);
    for (int i = 0; i < K * N; i++) B[i] = frand(&rng);
    nn_set_threads(1);
    gemm_own_nn(M, N, K, A, K, 1, B, N, C1, N, false);
    nn_set_threads(7);
    gemm_own_nn(M, N, K, A, K, 1, B, N, C2, N, false);
    CHECK(memcmp(C1, C2, sizeof(float) * (size_t)M * N) == 0);
    nn_set_threads(1);
    gemm_own_nt(M, N, K, A, K, B, K, C1, N, false);
    nn_set_threads(5);
    gemm_own_nt(M, N, K, A, K, B, K, C2, N, false);
    CHECK(memcmp(C1, C2, sizeof(float) * (size_t)M * N) == 0);
    nn_set_threads(0);
    free(A); free(B); free(C1); free(C2);
}

TEST(gemm_blas_matches_own_if_compiled_in, "Z-03") {
    if (!gemm_blas_compiled()) { printf("    (ohne BLAS übersetzt: übersprungen)\n"); return; }
    Rng rng;
    rng_seed(&rng, 3);
    int M = 77, N = 169, K = 131;
    float *A = malloc(sizeof(float) * (size_t)M * K), *B = malloc(sizeof(float) * (size_t)K * N);
    float *C1 = malloc(sizeof(float) * (size_t)M * N), *C2 = malloc(sizeof(float) * (size_t)M * N);
    float *At = malloc(sizeof(float) * (size_t)M * K), *Bt = malloc(sizeof(float) * (size_t)N * K);
    for (int i = 0; i < M * K; i++) A[i] = frand(&rng);
    for (int i = 0; i < K * N; i++) B[i] = frand(&rng);
    for (int i = 0; i < M; i++) for (int k = 0; k < K; k++) At[(size_t)k * M + i] = A[(size_t)i * K + k];
    for (int k = 0; k < K; k++) for (int j = 0; j < N; j++) Bt[(size_t)j * K + k] = B[(size_t)k * N + j];
    double tol = 1e-4 * sqrt((double)K);
    gemm_use_blas(true);
    gemm_nn(M, N, K, A, K, 1, B, N, C1, N, false);
    gemm_use_blas(false);
    gemm_nn(M, N, K, A, K, 1, B, N, C2, N, false);
    for (int i = 0; i < M * N; i++) if (fabs(C1[i] - C2[i]) > tol) { CHECK(0); break; }
    gemm_use_blas(true);
    gemm_nn(M, N, K, At, 1, M, B, N, C1, N, false);
    for (int i = 0; i < M * N; i++) if (fabs(C1[i] - C2[i]) > tol) { CHECK(0); break; }
    gemm_nt(M, N, K, A, K, Bt, K, C1, N, false);
    for (int i = 0; i < M * N; i++) if (fabs(C1[i] - C2[i]) > tol) { CHECK(0); break; }
    gemm_use_blas(true);
    free(A); free(B); free(C1); free(C2); free(At); free(Bt);
}

/* --- Netz: Daten und Hilfen ------------------------------------------------------------------------------- */

typedef struct {
    int B, in;
    float *x, *policy, *value;
    uint8_t *mask;
    int8_t *tricks;
} Data;

static Data make_data(int B, int in, uint64_t seed, bool peaked) {
    Rng rng;
    rng_seed(&rng, seed);
    Data d = {B, in, malloc(sizeof(float) * (size_t)B * in), calloc((size_t)B * NET_POLICY, sizeof(float)),
              malloc(sizeof(float) * (size_t)B), calloc((size_t)B * NET_POLICY, 1), malloc((size_t)B)};
    for (int i = 0; i < B * in; i++) d.x[i] = frand(&rng);
    for (int i = 0; i < B; i++) {
        int nl = 2 + (int)rng_below(&rng, 5);
        int idx[8];
        for (int k = 0; k < nl; k++) {
            int a;
            bool dup;
            do {
                a = (int)rng_below(&rng, NET_POLICY);
                dup = false;
                for (int q = 0; q < k; q++) dup |= idx[q] == a;
            } while (dup);
            idx[k] = a;
            d.mask[(size_t)i * NET_POLICY + a] = 1;
        }
        double z = 0, w[8];
        int best = (int)rng_below(&rng, (uint64_t)nl);
        for (int k = 0; k < nl; k++) { w[k] = peaked ? (k == best ? 8.0 : 0.5) : 0.2 + rng_double(&rng); z += w[k]; }
        for (int k = 0; k < nl; k++) d.policy[(size_t)i * NET_POLICY + idx[k]] = (float)(w[k] / z);
        d.value[i] = (float)(frand(&rng) * 30.0);
        d.tricks[i] = (int8_t)(i % 7 == 0 ? -1 : (int)rng_below(&rng, 8));
    }
    return d;
}
static void free_data(Data *d) { free(d->x); free(d->policy); free(d->value); free(d->mask); free(d->tricks); }

static NetBatch batch_of(const Data *d, float wp, float wv, float wa) {
    NetBatch b = {d->x, d->mask, d->policy, d->value, d->tricks, d->B, wp, wv, wa};
    return b;
}

/* --- Gradiententest für jede Schicht und jeden Verlust ------------------------------------------------------ */

static void gradient_check(float wp, float wv, float wa) {
    NetArch a = {12, 2, {10, 8}, NET_KIND_POLICY};
    Net *n = net_create(&a, 7);
    CHECK(n && net_reserve(n, 16));
    if (!n) return;
    /* Köpfe nicht winzig lassen, damit die Gradienten etwas Gewicht haben */
    Rng rng;
    rng_seed(&rng, 99);
    for (size_t i = 0; i < n->nparams; i++) n->params[i] += 0.05f * frand(&rng);
    Data d = make_data(9, 12, 5, false);
    NetBatch b = batch_of(&d, wp, wv, wa);
    NetLoss L;
    net_loss(n, &b, true, &L);
    float *g = malloc(sizeof(float) * n->nparams);
    memcpy(g, n->grads, sizeof(float) * n->nparams);
    int checked = 0, bad = 0;
    for (int l = 0; l < n->nlayers; l++) {
        for (int part = 0; part < 2; part++) {
            size_t off = part == 0 ? n->layer[l].woff : n->layer[l].boff;
            size_t cnt = part == 0 ? (size_t)n->layer[l].in * n->layer[l].out : (size_t)n->layer[l].out;
            int samples = cnt < 14 ? (int)cnt : 14;
            for (int s = 0; s < samples; s++) {
                size_t i = off + (cnt <= 14 ? (size_t)s : rng_below(&rng, cnt));
                float old = n->params[i];
                const float eps = 2e-3f;
                NetLoss lp, lm;
                n->params[i] = old + eps;
                net_loss(n, &b, false, &lp);
                n->params[i] = old - eps;
                net_loss(n, &b, false, &lm);
                n->params[i] = old;
                double num = (lp.total - lm.total) / (2.0 * eps);
                double an = g[i];
                double tol = 4e-3 + 2e-2 * fmax(fabs(num), fabs(an));
                checked++;
                if (fabs(num - an) > tol) {
                    bad++;
                    printf("    Schicht %d %s[%zu]: analytisch %.6g, numerisch %.6g\n", l, part ? "b" : "W", i - off, an, num);
                }
            }
        }
    }
    CHECK(checked > 40);
    CHECK_EQ_INT(bad, 0);
    free(g);
    free_data(&d);
    net_free(n);
}

TEST(gradient_policy_loss_every_layer, "Z-04") { gradient_check(1.0f, 0.0f, 0.0f); }
TEST(gradient_value_loss_every_layer, "Z-04") { gradient_check(0.0f, 1.0f, 0.0f); }
TEST(gradient_aux_loss_every_layer, "Z-04") { gradient_check(0.0f, 0.0f, 1.0f); }
TEST(gradient_combined_loss_every_layer, "Z-04") { gradient_check(0.7f, 1.3f, 0.4f); }

TEST(policy_softmax_ignores_illegal_actions, "Z-05") {
    NetArch a = {6, 1, {8}, NET_KIND_POLICY};
    Net *n = net_create(&a, 3);
    net_reserve(n, 4);
    Data d = make_data(4, 6, 8, false);
    float probs[4 * NET_POLICY], val[4];
    net_infer(n, d.x, d.mask, 4, probs, val);
    for (int i = 0; i < 4; i++) {
        double sum = 0;
        for (int k = 0; k < NET_POLICY; k++) {
            if (!d.mask[i * NET_POLICY + k]) CHECK(probs[i * NET_POLICY + k] == 0.0f);
            sum += probs[i * NET_POLICY + k];
        }
        CHECK(fabs(sum - 1.0) < 1e-5);
    }
    /* Der Verlust ist die Kreuzentropie gegen das Ziel: p = q ergibt die Entropie des Ziels als Minimum */
    free_data(&d);
    net_free(n);
}

TEST(adamw_step_matches_reference_formula, "Z-06") {
    NetArch a = {2, 1, {2}, NET_KIND_POLICY};
    Net *n = net_create(&a, 1);
    for (size_t i = 0; i < n->nparams; i++) { n->params[i] = 0.5f; n->grads[i] = 0.25f; n->m[i] = n->v[i] = 0; }
    NetOptim o = net_optim_default();
    o.lr = 0.1f; o.weight_decay = 0.5f; o.clip_norm = 0;
    net_adamw_step(n, &o);
    /* erster Schritt: m̂ = g, v̂ = g² ⇒ Update = lr · g/(|g|+eps) = lr; Gewichte zusätzlich lr·wd·w */
    const NetLayer *L = &n->layer[0];
    CHECK(fabsf(n->params[L->woff] - (0.5f - 0.1f - 0.1f * 0.5f * 0.5f)) < 1e-5f);
    CHECK(fabsf(n->params[L->boff] - (0.5f - 0.1f)) < 1e-5f);   /* Bias ohne Decay */
    /* Clipping: Norm wird gemeldet und der Schritt skaliert */
    for (size_t i = 0; i < n->nparams; i++) n->grads[i] = 10.0f;
    o.clip_norm = 1.0f;
    double norm = net_adamw_step(n, &o);
    CHECK(norm > 10.0);
    net_free(n);
}

/* --- Auswendiglernen ---------------------------------------------------------------------------------------- */

TEST(tiny_dataset_is_memorised, "Z-07") {
    NetArch a = {20, 2, {64, 64}, NET_KIND_POLICY};
    Net *n = net_create(&a, 11);
    int B = 24;
    net_reserve(n, B);
    Data d = make_data(B, 20, 21, true);
    for (int i = 0; i < B; i++) d.tricks[i] = (int8_t)(i % 6);
    NetBatch b = batch_of(&d, 1.0f, 1.0f, 1.0f);
    NetOptim o = net_optim_default();
    o.lr = 5e-3f;
    o.weight_decay = 0;
    NetLoss first, last;
    for (int step = 0; step < 350; step++) {
        net_loss(n, &b, true, step == 0 ? &first : &last);
        net_adamw_step(n, &o);
    }
    net_loss(n, &b, false, &last);
    double ent = 0;   /* Entropie der Ziele = bestes erreichbares Policy-Ergebnis */
    for (int i = 0; i < B; i++)
        for (int k = 0; k < NET_POLICY; k++) {
            float q = d.policy[(size_t)i * NET_POLICY + k];
            if (q > 0) ent -= q * log(q);
        }
    ent /= B;
    CHECK(last.total < ent + 0.1);
    CHECK(first.total > last.total + 1.0);
    CHECK(last.policy < ent + 0.03);
    CHECK(last.value < 2e-3);
    CHECK(last.aux < 0.05);
    CHECK_EQ_INT(last.top1, last.policy_rows);
    free_data(&d);
    net_free(n);
}

/* --- Training ist unabhängig von der Threadzahl ------------------------------------------------------------- */

TEST(training_steps_are_identical_for_every_thread_count, "Z-02") {
    NetArch a = {40, 2, {48, 32}, NET_KIND_POLICY};
    Data d = make_data(64, 40, 4, false);
    NetBatch b = batch_of(&d, 1, 1, 1);
    float *res[2];
    int threads[2] = {1, 6};
    for (int r = 0; r < 2; r++) {
        nn_set_threads(threads[r]);
        Net *n = net_create(&a, 5);
        net_reserve(n, 64);
        NetOptim o = net_optim_default();
        for (int s = 0; s < 5; s++) { net_loss(n, &b, true, NULL); net_adamw_step(n, &o); }
        res[r] = malloc(sizeof(float) * n->nparams);
        memcpy(res[r], n->params, sizeof(float) * n->nparams);
        if (r == 1) CHECK(memcmp(res[0], res[1], sizeof(float) * n->nparams) == 0);
        net_free(n);
    }
    nn_set_threads(0);
    free(res[0]); free(res[1]);
    free_data(&d);
}

/* --- Modelldatei -------------------------------------------------------------------------------------------- */

static void patch_u32(const char *path, long off, uint32_t v) {
    FILE *f = fopen(path, "r+b");
    CHECK(f != NULL);
    if (!f) return;
    fseek(f, off, SEEK_SET);
    fwrite(&v, 4, 1, f);
    fclose(f);
}

TEST(save_and_load_give_identical_outputs, "Z-08") {
    fs_mkdirs("build/test-nn");
    NetArch a = {FEATURE_DIM, 2, {32, 16}, NET_KIND_POLICY};
    Net *n = net_create(&a, 17);
    net_reserve(n, 8);
    n->meta.generation = 3;
    n->meta.train_examples = 12345;
    n->meta.val_loss = 1.5f;
    snprintf(n->meta.note, sizeof n->meta.note, "Probe");
    Data d = make_data(8, FEATURE_DIM, 31, false);
    char err[200];
    CHECK(net_save(n, "build/test-nn/m.wznn", false, err, sizeof err));
    bool opt = true;
    Net *m = net_load("build/test-nn/m.wznn", &opt, err, sizeof err);
    CHECK(m != NULL);
    CHECK(!opt);
    if (m) {
        net_reserve(m, 8);
        CHECK_EQ_INT(m->meta.generation, 3);
        CHECK_EQ_U64(m->meta.train_examples, 12345);
        CHECK(m->meta.val_loss == 1.5f);
        CHECK_EQ_STR(m->meta.note, "Probe");
        float p1[8 * NET_POLICY], p2[8 * NET_POLICY], v1[8], v2[8];
        net_infer(n, d.x, d.mask, 8, p1, v1);
        net_infer(m, d.x, d.mask, 8, p2, v2);
        CHECK(memcmp(p1, p2, sizeof p1) == 0);
        CHECK(memcmp(v1, v2, sizeof v1) == 0);
        CHECK(memcmp(n->aux, m->aux, sizeof(float) * 8 * NET_AUX) == 0);
        net_free(m);
    }
    /* Checkpoint mit Adam-Momenten */
    for (size_t i = 0; i < n->nparams; i++) { n->m[i] = (float)i * 1e-6f; n->v[i] = (float)i * 2e-6f; }
    CHECK(net_save(n, "build/test-nn/c.ckpt", true, err, sizeof err));
    m = net_load("build/test-nn/c.ckpt", &opt, err, sizeof err);
    CHECK(m && opt);
    if (m) {
        CHECK(memcmp(m->m, n->m, sizeof(float) * n->nparams) == 0);
        CHECK(memcmp(m->v, n->v, sizeof(float) * n->nparams) == 0);
        net_free(m);
    }
    NetArch pa;
    NetMeta pm;
    CHECK(net_peek("build/test-nn/m.wznn", &pa, &pm, err, sizeof err));
    CHECK_EQ_INT(pa.nh, 2);
    CHECK_EQ_INT(pa.h[1], 16);
    CHECK(!fs_file_exists("build/test-nn/m.wznn.tmp"));
    free_data(&d);
    net_free(n);
}

TEST(load_rejects_wrong_version_and_damage, "Z-09") {
    fs_mkdirs("build/test-nn");
    NetArch a = {FEATURE_DIM, 1, {8}, NET_KIND_POLICY};
    Net *n = net_create(&a, 2);
    char err[200];
    CHECK(net_save(n, "build/test-nn/good.wznn", false, err, sizeof err));
    Net *good = net_load("build/test-nn/good.wznn", NULL, err, sizeof err);
    CHECK(good != NULL);
    net_free(good);
    /* Formatversion (Offset 4) und Merkmalsversion (Offset 8) verändern – die Prüfsumme muss mitgezogen werden,
     * deshalb schreiben wir sie neu: einfacher ist, eine Datei zu bauen und die Prüfsumme zu ignorieren; die
     * Ablehnung kommt dann von der Prüfsumme. Beide Ursachen müssen sauber gemeldet werden. */
    const char *cases[] = {"fmt", "feat", "crc", "trunc", "magic", "missing"};
    for (int c = 0; c < 6; c++) {
        char path[100];
        snprintf(path, sizeof path, "build/test-nn/bad-%s.wznn", cases[c]);
        FILE *src = fopen("build/test-nn/good.wznn", "rb"), *dst = fopen(path, "wb");
        char buf[1 << 16];
        size_t r = fread(buf, 1, sizeof buf, src);
        fclose(src);
        size_t w = r;
        if (c == 3) w = r / 2;
        fwrite(buf, 1, w, dst);
        fclose(dst);
        if (c == 0) patch_u32(path, 4, 99);
        if (c == 1) patch_u32(path, 8, FEATURE_VERSION + 1);
        if (c == 2) patch_u32(path, 200, 0xDEADBEEF);
        if (c == 4) patch_u32(path, 0, 0x11111111);
        Net *m = net_load(c == 5 ? "build/test-nn/gibt-es-nicht.wznn" : path, NULL, err, sizeof err);
        CHECK(m == NULL);
        CHECK(err[0] != 0);
        if (m) net_free(m);
    }
    net_free(n);
}

/* Die Prüfsumme wird von net_save berechnet; diese Fälle verändern Format-/Merkmalsversion und bauen die
 * Prüfsumme neu, damit die Ablehnung wirklich von der Versionsprüfung kommt und nicht vom Hash. */
TEST(load_rejects_wrong_format_and_feature_version_with_valid_checksum, "Z-09") {
    fs_mkdirs("build/test-nn");
    NetArch a = {FEATURE_DIM, 1, {8}, NET_KIND_POLICY};
    Net *n = net_create(&a, 2);
    char err[200];
    CHECK(net_save(n, "build/test-nn/v.wznn", false, err, sizeof err));
    long long sz = fs_file_size("build/test-nn/v.wznn");
    uint8_t *buf = malloc((size_t)sz);
    FILE *f = fopen("build/test-nn/v.wznn", "rb");
    CHECK(fread(buf, 1, (size_t)sz, f) == (size_t)sz);
    fclose(f);
    for (int c = 0; c < 2; c++) {
        uint8_t *b2 = malloc((size_t)sz);
        memcpy(b2, buf, (size_t)sz);
        uint32_t bad = c == 0 ? 7 : FEATURE_VERSION + 5;
        memcpy(b2 + (c == 0 ? 4 : 8), &bad, 4);
        uint64_t h = fnv64_update(FNV64_INIT, b2, (size_t)sz - 8);
        memcpy(b2 + sz - 8, &h, 8);
        f = fopen("build/test-nn/w.wznn", "wb");
        fwrite(b2, 1, (size_t)sz, f);
        fclose(f);
        Net *m = net_load("build/test-nn/w.wznn", NULL, err, sizeof err);
        CHECK(m == NULL);
        CHECK(strstr(err, c == 0 ? "Formatversion" : "Merkmalsversion") != NULL);
        free(b2);
    }
    free(buf);
    net_free(n);
}

TEST(arch_parse_and_format, "Z-01") {
    NetArch a;
    CHECK(net_arch_parse(&a, 100, "512,512,256"));
    CHECK_EQ_INT(a.nh, 3);
    CHECK_EQ_INT(a.h[2], 256);
    CHECK(net_arch_parse(&a, 100, "64"));
    CHECK(!net_arch_parse(&a, 100, ""));
    CHECK(!net_arch_parse(&a, 100, "64,,32"));
    CHECK(!net_arch_parse(&a, 100, "64,x"));
    CHECK(!net_arch_parse(&a, 100, "64,"));
    CHECK(!net_arch_parse(&a, 100, "0"));
    CHECK(!net_arch_parse(&a, 100, "1,1,1,1,1,1,1,1,1"));
    CHECK_EQ_INT(net_param_count(&(NetArch){4, 1, {3}, NET_KIND_POLICY}) > 0, 1);
}

int main(void) {
    RUN(gemm_own_matches_naive_for_odd_shapes);
    RUN(gemm_own_is_identical_for_every_thread_count);
    RUN(gemm_blas_matches_own_if_compiled_in);
    RUN(gradient_policy_loss_every_layer);
    RUN(gradient_value_loss_every_layer);
    RUN(gradient_aux_loss_every_layer);
    RUN(gradient_combined_loss_every_layer);
    RUN(policy_softmax_ignores_illegal_actions);
    RUN(adamw_step_matches_reference_formula);
    RUN(tiny_dataset_is_memorised);
    RUN(training_steps_are_identical_for_every_thread_count);
    RUN(save_and_load_give_identical_outputs);
    RUN(load_rejects_wrong_version_and_damage);
    RUN(load_rejects_wrong_format_and_feature_version_with_valid_checksum);
    RUN(arch_parse_and_format);
    return test_report();
}
