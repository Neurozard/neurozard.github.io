#define _POSIX_C_SOURCE 200809L
#include "nn/net.h"

#include <math.h>
#include "core/omp_shim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core/fsutil.h"
#include "core/rng.h"
#include "features/features.h"
#include "nn/gemm.h"

/* --- Architektur ---------------------------------------------------------------------------------------------- */

NetArch net_arch_default(int in_dim) {
    NetArch a;
    memset(&a, 0, sizeof a);
    a.in_dim = in_dim;
    a.nh = 3;
    a.h[0] = 512;
    a.h[1] = 512;
    a.h[2] = 256;
    return a;
}

bool net_arch_parse(NetArch *a, int in_dim, const char *text) {
    memset(a, 0, sizeof *a);
    a->in_dim = in_dim;
    const char *p = text;
    while (*p) {
        char *e;
        long v = strtol(p, &e, 10);
        if (e == p || v < 1 || v > 8192 || a->nh >= NET_MAX_HIDDEN) return false;
        a->h[a->nh++] = (int)v;
        p = e;
        if (*p == ',') {
            p++;
            if (!*p) return false;
        } else if (*p) {
            return false;
        }
    }
    return a->nh >= 1;
}

bool net_arch_parse_wert(NetArch *a, int in_dim, const char *text) {
    if (!net_arch_parse(a, in_dim, text)) return false;
    a->kind = NET_KIND_WERT;
    return true;
}

void net_arch_format(const NetArch *a, char *buf, size_t cap) {
    size_t n = (size_t)snprintf(buf, cap, "%d", a->in_dim);
    for (int i = 0; i < a->nh && n < cap; i++) n += (size_t)snprintf(buf + n, cap - n, "-%d", a->h[i]);
    if (n >= cap) return;
    if (a->kind == NET_KIND_WERT) snprintf(buf + n, cap - n, "-[Wert|1|%d]", NET_AUX);
    else snprintf(buf + n, cap - n, "-[%d|1|%d]", NET_POLICY, NET_AUX);
}

static bool arch_valid(const NetArch *a) {
    if (a->in_dim < 1 || a->in_dim > 100000 || a->nh < 1 || a->nh > NET_MAX_HIDDEN) return false;
    if (a->kind != NET_KIND_POLICY && a->kind != NET_KIND_WERT) return false;
    for (int i = 0; i < a->nh; i++)
        if (a->h[i] < 1 || a->h[i] > 8192) return false;
    return true;
}

static size_t round16(size_t n) { return (n + 15) / 16 * 16; }

static int build_layers(const NetArch *a, NetLayer *l, size_t *total) {
    int n = 0;
    size_t off = 0;
    int in = a->in_dim;
    for (int i = 0; i < a->nh; i++) {
        l[n].in = in;
        l[n].out = a->h[i];
        in = a->h[i];
        n++;
    }
    int outs[3] = {a->kind == NET_KIND_WERT ? 0 : NET_POLICY, 1, NET_AUX};   /* Wertnetz: Policy-Kopf mit 0 Ausgaben = nicht vorhanden */
    for (int k = 0; k < 3; k++) {
        l[n].in = in;
        l[n].out = outs[k];
        n++;
    }
    for (int i = 0; i < n; i++) {
        l[i].woff = off;
        off += round16((size_t)l[i].in * (size_t)l[i].out);
        l[i].boff = off;
        off += round16((size_t)l[i].out);
    }
    *total = off;
    return n;
}

size_t net_param_count(const NetArch *a) {
    NetLayer l[NET_MAX_HIDDEN + 3];
    size_t t;
    build_layers(a, l, &t);
    return t;
}

double net_flops_forward(const NetArch *a) {
    NetLayer l[NET_MAX_HIDDEN + 3];
    size_t t;
    int n = build_layers(a, l, &t);
    double f = 0;
    for (int i = 0; i < n; i++) f += 2.0 * l[i].in * l[i].out;
    return f;
}

static void *amalloc(size_t bytes) {
    size_t b = (bytes + 63) / 64 * 64;
    if (b == 0) b = 64;
    void *p = aligned_alloc(64, b);
    if (p) memset(p, 0, b);
    return p;
}

static double gauss(Rng *r) {
    double u1 = rng_double(r), u2 = rng_double(r);
    if (u1 < 1e-300) u1 = 1e-300;
    return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}

Net *net_create(const NetArch *arch, uint64_t seed) {
    if (!arch_valid(arch)) return NULL;
    Net *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    n->arch = *arch;
    n->nlayers = build_layers(arch, n->layer, &n->nparams);
    n->params = amalloc(n->nparams * sizeof(float));
    n->grads = amalloc(n->nparams * sizeof(float));
    n->m = amalloc(n->nparams * sizeof(float));
    n->v = amalloc(n->nparams * sizeof(float));
    if (!n->params || !n->grads || !n->m || !n->v) { net_free(n); return NULL; }
    Rng rng;
    rng_seed(&rng, seed);
    for (int i = 0; i < n->nlayers; i++) {
        bool head = i >= arch->nh;
        double std = sqrt((head ? 0.02 : 2.0) / (double)n->layer[i].in);   /* He; Köpfe klein, damit der Start ruhig ist */
        size_t cnt = (size_t)n->layer[i].in * (size_t)n->layer[i].out;
        for (size_t k = 0; k < cnt; k++) n->params[n->layer[i].woff + k] = (float)(std * gauss(&rng));
    }
    n->meta.created = (int64_t)time(NULL);
    n->meta.val_loss = n->meta.val_policy = n->meta.val_value = n->meta.val_aux = NAN;
    return n;
}

void net_free(Net *n) {
    if (!n) return;
    if (!n->params_shared) free(n->params);
    free(n->grads); free(n->m); free(n->v);
    for (int i = 0; i < NET_MAX_HIDDEN; i++) free(n->act[i]);
    free(n->logits); free(n->probs); free(n->value); free(n->aux); free(n->auxp);
    free(n->g[0]); free(n->g[1]); free(n->dlog); free(n->dval); free(n->daux); free(n->rowloss);
    free(n);
}

Net *net_clone_infer(const Net *src, int batch) {
    Net *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    n->arch = src->arch;
    n->nlayers = src->nlayers;
    memcpy(n->layer, src->layer, sizeof n->layer);
    n->nparams = src->nparams;
    n->params = src->params;
    n->params_shared = true;
    n->meta = src->meta;
    if (!net_reserve(n, batch < 1 ? 1 : batch)) { net_free(n); return NULL; }
    return n;
}

bool net_reserve(Net *n, int batch) {
    if (batch <= n->cap) return true;
    size_t B = (size_t)batch;
    int hmax = 1;
    for (int i = 0; i < n->arch.nh; i++) {
        free(n->act[i]);
        n->act[i] = amalloc(B * (size_t)n->arch.h[i] * sizeof(float));
        if (!n->act[i]) return false;
        if (n->arch.h[i] > hmax) hmax = n->arch.h[i];
    }
    float **bufs[] = {&n->logits, &n->probs, &n->value, &n->aux, &n->auxp, &n->g[0], &n->g[1], &n->dlog, &n->dval, &n->daux};
    size_t sizes[] = {B * NET_POLICY, B * NET_POLICY, B, B * NET_AUX, B * NET_AUX, B * (size_t)hmax, B * (size_t)hmax,
                      B * NET_POLICY, B, B * NET_AUX};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        free(*bufs[i]);
        *bufs[i] = amalloc(sizes[i] * sizeof(float));
        if (!*bufs[i]) return false;
    }
    free(n->rowloss);
    n->rowloss = amalloc(B * 3 * sizeof(double));
    if (!n->rowloss) return false;
    n->cap = batch;
    return true;
}

/* --- Vorwärts ------------------------------------------------------------------------------------------------- */

static void bias_act(float *a, const float *bias, int B, int N, bool relu) {
    int nt = nn_threads();
    bool par = nt > 1 && (long)B * N > 20000;
#pragma omp parallel for schedule(static) num_threads(nt) if (par)
    for (int i = 0; i < B; i++) {
        float *r = a + (size_t)i * N;
        if (relu) for (int j = 0; j < N; j++) { float v = r[j] + bias[j]; r[j] = v > 0.0f ? v : 0.0f; }
        else for (int j = 0; j < N; j++) r[j] += bias[j];
    }
}

void net_forward(Net *n, const float *x, int B) {
    n->x = x;
    const float *in = x;
    int nh = n->arch.nh;
    for (int l = 0; l < nh; l++) {
        const NetLayer *L = &n->layer[l];
        gemm_nn(B, L->out, L->in, in, L->in, 1, n->params + L->woff, L->out, n->act[l], L->out, false);
        bias_act(n->act[l], n->params + L->boff, B, L->out, true);
        in = n->act[l];
    }
    float *outs[3] = {n->logits, n->value, n->aux};
    for (int k = 0; k < 3; k++) {
        const NetLayer *L = &n->layer[nh + k];
        if (L->out == 0) continue;
        gemm_nn(B, L->out, L->in, in, L->in, 1, n->params + L->woff, L->out, outs[k], L->out, false);
        bias_act(outs[k], n->params + L->boff, B, L->out, false);
    }
}

void net_forward_sparse(Net *n, const float *x, int B) {
    n->x = x;
    int nh = n->arch.nh;
    const NetLayer *L0 = &n->layer[0];
    const int in0 = L0->in, out0 = L0->out;
    const float *W = n->params + L0->woff, *bias = n->params + L0->boff;
    for (int i = 0; i < B; i++) {
        float *y = n->act[0] + (size_t)i * (size_t)out0;
        const float *xi = x + (size_t)i * (size_t)in0;
        memcpy(y, bias, sizeof(float) * (size_t)out0);
        for (int j = 0; j < in0; j++) {
            float v = xi[j];
            if (v == 0.0f) continue;
            const float *w = W + (size_t)j * (size_t)out0;
            for (int k = 0; k < out0; k++) y[k] += v * w[k];
        }
        for (int k = 0; k < out0; k++) if (y[k] < 0.0f) y[k] = 0.0f;
    }
    const float *in = n->act[0];
    for (int l = 1; l < nh; l++) {
        const NetLayer *L = &n->layer[l];
        gemm_nn(B, L->out, L->in, in, L->in, 1, n->params + L->woff, L->out, n->act[l], L->out, false);
        bias_act(n->act[l], n->params + L->boff, B, L->out, true);
        in = n->act[l];
    }
    float *outs[3] = {n->logits, n->value, n->aux};
    for (int k = 0; k < 3; k++) {
        const NetLayer *L = &n->layer[nh + k];
        if (L->out == 0) continue;
        gemm_nn(B, L->out, L->in, in, L->in, 1, n->params + L->woff, L->out, outs[k], L->out, false);
        bias_act(outs[k], n->params + L->boff, B, L->out, false);
    }
}

/* Maskierte Softmax einer Zeile. Gibt den Index des größten Eintrags zurück (−1 ohne legale Aktion). */
static int masked_softmax(const float *logit, const uint8_t *mask, float *p, int N) {
    float mx = -INFINITY;
    int arg = -1;
    for (int i = 0; i < N; i++)
        if (mask[i] && logit[i] > mx) { mx = logit[i]; arg = i; }
    if (arg < 0) { memset(p, 0, sizeof(float) * (size_t)N); return -1; }
    double z = 0;
    for (int i = 0; i < N; i++) {
        p[i] = mask[i] ? expf(logit[i] - mx) : 0.0f;
        z += p[i];
    }
    float inv = (float)(1.0 / z);
    for (int i = 0; i < N; i++) p[i] *= inv;
    return arg;
}

void net_infer(Net *n, const float *x, const uint8_t *mask, int B, float *probs, float *value) {
    net_forward(n, x, B);
    for (int i = 0; i < B; i++) {
        if (probs) masked_softmax(n->logits + (size_t)i * NET_POLICY, mask + (size_t)i * NET_POLICY, probs + (size_t)i * NET_POLICY, NET_POLICY);
        if (value) value[i] = n->value[i] * NET_VALUE_SCALE;
    }
}

/* --- Verlust und Rückwärtslauf --------------------------------------------------------------------------------- */

static void col_sum(const float *g, int B, int N, float *out) {
    int nt = nn_threads();
    bool par = nt > 1 && (long)B * N > 50000;
#pragma omp parallel for schedule(static) num_threads(nt) if (par)
    for (int j = 0; j < N; j++) {
        float s = 0;
        for (int i = 0; i < B; i++) s += g[(size_t)i * N + j];
        out[j] = s;
    }
}

static void relu_mask(float *g, const float *act, size_t cnt) {
    int nt = nn_threads();
    bool par = nt > 1 && cnt > 100000;
#pragma omp parallel for schedule(static) num_threads(nt) if (par)
    for (size_t i = 0; i < cnt; i++)
        if (act[i] <= 0.0f) g[i] = 0.0f;
}

void net_loss(Net *n, const NetBatch *b, bool backward, NetLoss *out) {
    int B = b->B;
    NetLoss st;
    memset(&st, 0, sizeof st);
    net_forward(n, b->x, B);
    double *rl_p = n->rowloss, *rl_v = n->rowloss + B, *rl_a = n->rowloss + 2 * (size_t)B;
    long top1 = 0, prow = 0, arow = 0;
    const bool wert = n->arch.kind == NET_KIND_WERT;
    float inv = 1.0f / (float)B;
    int nt = nn_threads();
    bool par = nt > 1 && B > 16;
    /* Zeilen: Policy-Softmax, Policy-Verlust, Aux-Softmax, Aux-Verlust, Value-Verlust und Gradienten an den Logits */
#pragma omp parallel for schedule(static) num_threads(nt) if (par)
    for (int i = 0; i < B; i++) {
        float *p = n->probs + (size_t)i * NET_POLICY;
        float *dl = n->dlog + (size_t)i * NET_POLICY;
        rl_p[i] = 0;
        if (wert) {
            /* Wertnetz: kein Policy-Kopf */
        } else {
        const uint8_t *mask = b->mask + (size_t)i * NET_POLICY;
        int arg = masked_softmax(n->logits + (size_t)i * NET_POLICY, mask, p, NET_POLICY);
        int nlegal = 0;
        for (int a = 0; a < NET_POLICY; a++) nlegal += mask[a];
        memset(dl, 0, sizeof(float) * NET_POLICY);
        if (b->policy && nlegal >= 2 && arg >= 0) {
            const float *q = b->policy + (size_t)i * NET_POLICY;
            double ce = 0;
            for (int a = 0; a < NET_POLICY; a++) {
                if (!mask[a]) continue;
                if (q[a] > 0) ce -= (double)q[a] * log((double)p[a] > 1e-30 ? (double)p[a] : 1e-30);
                dl[a] = (p[a] - q[a]) * b->w_policy * inv;
            }
            rl_p[i] = ce;
        }
        }
        /* Value */
        double dv = (double)n->value[i] - (double)b->value[i] / NET_VALUE_SCALE;
        rl_v[i] = dv * dv;
        n->dval[i] = (float)(2.0 * dv) * b->w_value * inv;
        /* Stichzahl */
        float *ap = n->auxp + (size_t)i * NET_AUX;
        float *da = n->daux + (size_t)i * NET_AUX;
        uint8_t all[NET_AUX];
        memset(all, 1, sizeof all);
        masked_softmax(n->aux + (size_t)i * NET_AUX, all, ap, NET_AUX);
        int t = b->tricks ? b->tricks[i] : -1;
        if (t >= 0 && t < NET_AUX) {
            rl_a[i] = -log((double)ap[t] > 1e-30 ? (double)ap[t] : 1e-30);
            for (int a = 0; a < NET_AUX; a++) da[a] = (ap[a] - (a == t ? 1.0f : 0.0f)) * b->w_aux * inv;
        } else {
            rl_a[i] = 0;
            memset(da, 0, sizeof(float) * NET_AUX);
        }
    }
    /* Summen in fester Reihenfolge (unabhängig von der Threadzahl) */
    for (int i = 0; i < B; i++) {
        const uint8_t *mask = wert ? NULL : b->mask + (size_t)i * NET_POLICY;
        int nlegal = 0, arg = -1, qarg = -1;
        float pm = -1, qm = -1;
        for (int a = 0; a < NET_POLICY && !wert; a++) {
            if (!mask[a]) continue;
            nlegal++;
            if (n->probs[(size_t)i * NET_POLICY + a] > pm) { pm = n->probs[(size_t)i * NET_POLICY + a]; arg = a; }
            if (b->policy && b->policy[(size_t)i * NET_POLICY + a] > qm) { qm = b->policy[(size_t)i * NET_POLICY + a]; qarg = a; }
        }
        if (!wert && b->policy && nlegal >= 2) {
            st.policy += rl_p[i];
            prow++;
            if (arg == qarg) top1++;
        }
        st.value += rl_v[i];
        double d = ((double)n->value[i] - (double)b->value[i] / NET_VALUE_SCALE) * NET_VALUE_SCALE;
        st.value_sq_pts += d * d;
        if (b->tricks && b->tricks[i] >= 0 && b->tricks[i] < NET_AUX) { st.aux += rl_a[i]; arow++; }
    }
    st.rows = B;
    st.policy_rows = prow;
    st.aux_rows = arow;
    st.top1 = top1;
    if (prow) st.policy /= (double)prow;
    st.value /= (double)B;
    if (arow) st.aux /= (double)arow;
    st.total = b->w_policy * (prow ? st.policy * (double)prow / (double)B : 0.0) + b->w_value * st.value +
               b->w_aux * (arow ? st.aux * (double)arow / (double)B : 0.0);
    if (out) *out = st;
    if (!backward) return;

    /* Gradienten der Köpfe */
    int nh = n->arch.nh;
    const float *last = n->act[nh - 1];
    int hl = n->arch.h[nh - 1];
    const float *dh_heads[3] = {n->dlog, n->dval, n->daux};
    bool first_head = true;
    for (int k = 0; k < 3; k++) {
        const NetLayer *L = &n->layer[nh + k];
        if (L->out == 0) continue;
        gemm_nn(L->in, L->out, B, last, 1, L->in, dh_heads[k], L->out, n->grads + L->woff, L->out, false);
        col_sum(dh_heads[k], B, L->out, n->grads + L->boff);
        gemm_nt(B, hl, L->out, dh_heads[k], L->out, n->params + L->woff, L->out, n->g[0], hl, !first_head);
        first_head = false;
    }
    relu_mask(n->g[0], last, (size_t)B * hl);
    int cur = 0;
    for (int l = nh - 1; l >= 0; l--) {
        const NetLayer *L = &n->layer[l];
        const float *in_act = l > 0 ? n->act[l - 1] : b->x;
        gemm_nn(L->in, L->out, B, in_act, 1, L->in, n->g[cur], L->out, n->grads + L->woff, L->out, false);
        col_sum(n->g[cur], B, L->out, n->grads + L->boff);
        if (l > 0) {
            gemm_nt(B, L->in, L->out, n->g[cur], L->out, n->params + L->woff, L->out, n->g[1 - cur], L->in, false);
            relu_mask(n->g[1 - cur], n->act[l - 1], (size_t)B * L->in);
            cur = 1 - cur;
        }
    }
}

/* --- AdamW ---------------------------------------------------------------------------------------------------- */

NetOptim net_optim_default(void) {
    NetOptim o = {1e-3f, 0.9f, 0.999f, 1e-8f, 1e-2f, 1.0f};
    return o;
}

double net_adamw_step(Net *n, const NetOptim *o) {
    enum { CH = 8192 };
    size_t nch = (n->nparams + CH - 1) / CH;
    double *part = calloc(nch, sizeof(double));
    if (!part) return 0;
    int nt = nn_threads();
#pragma omp parallel for schedule(static) num_threads(nt)
    for (size_t c = 0; c < nch; c++) {
        size_t a = c * CH, e = a + CH < n->nparams ? a + CH : n->nparams;
        double s = 0;
        for (size_t i = a; i < e; i++) s += (double)n->grads[i] * (double)n->grads[i];
        part[c] = s;
    }
    double sq = 0;
    for (size_t c = 0; c < nch; c++) sq += part[c];
    free(part);
    double norm = sqrt(sq);
    float scale = 1.0f;
    if (o->clip_norm > 0 && norm > (double)o->clip_norm) scale = (float)((double)o->clip_norm / norm);
    n->meta.step++;
    double bc1 = 1.0 - pow((double)o->beta1, (double)n->meta.step);
    double bc2 = 1.0 - pow((double)o->beta2, (double)n->meta.step);
    float step_lr = (float)((double)o->lr * sqrt(bc2) / bc1);
    for (int l = 0; l < n->nlayers; l++) {
        for (int part_i = 0; part_i < 2; part_i++) {   /* 0 = Gewichte (mit Decay), 1 = Biases (ohne) */
            size_t off = part_i == 0 ? n->layer[l].woff : n->layer[l].boff;
            size_t cnt = part_i == 0 ? (size_t)n->layer[l].in * (size_t)n->layer[l].out : (size_t)n->layer[l].out;
            float wd = part_i == 0 ? o->weight_decay : 0.0f;
            float *p = n->params + off, *g = n->grads + off, *m = n->m + off, *v = n->v + off;
#pragma omp parallel for schedule(static) num_threads(nt) if (cnt > 50000)
            for (size_t i = 0; i < cnt; i++) {
                float gi = g[i] * scale;
                m[i] = o->beta1 * m[i] + (1.0f - o->beta1) * gi;
                v[i] = o->beta2 * v[i] + (1.0f - o->beta2) * gi * gi;
                p[i] -= step_lr * m[i] / (sqrtf(v[i]) + o->eps * (float)sqrt(bc2)) + o->lr * wd * p[i];
            }
        }
    }
    return norm;
}

/* --- Datei ---------------------------------------------------------------------------------------------------- */

typedef struct {
    FILE *f;
    uint64_t h;
    bool ok;
} Wr;

static void wr(Wr *w, const void *p, size_t len) {
    if (!w->ok) return;
    if (fwrite(p, 1, len, w->f) != len) { w->ok = false; return; }
    w->h = fnv64_update(w->h, p, len);
}
static void wr_u32(Wr *w, uint32_t v) { wr(w, &v, 4); }
static void wr_u64(Wr *w, uint64_t v) { wr(w, &v, 8); }

static void set_err(char *err, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#include <stdarg.h>
static void set_err(char *err, size_t cap, const char *fmt, ...) {
    if (!err || !cap) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

static uint32_t feature_version_of(const NetArch *a) {
    if (a->kind == NET_KIND_WERT) return a->in_dim == FULL_FEATURE_DIM ? FULL_FEATURE_VERSION : 0;
    return a->in_dim == FEATURE_DIM ? FEATURE_VERSION : 0;
}

bool net_save(const Net *n, const char *path, bool with_opt, char *err, size_t cap) {
    char tmp[1100];
    FILE *f = fs_tmp_open(path, tmp, sizeof tmp);
    if (!f) { set_err(err, cap, "Datei „%s“ lässt sich nicht schreiben.", path); return false; }
    Wr w = {f, FNV64_INIT, true};
    wr(&w, "WZNN", 4);
    wr_u32(&w, NET_FORMAT_VERSION);
    wr_u32(&w, feature_version_of(&n->arch));
    wr_u32(&w, (uint32_t)n->arch.in_dim);
    wr_u32(&w, (with_opt ? 1u : 0u) | (n->arch.kind == NET_KIND_WERT ? 2u : 0u));   /* Bit 0: Adam-Momente, Bit 1: Wertnetz */
    wr_u32(&w, (uint32_t)n->arch.in_dim);
    wr_u32(&w, (uint32_t)n->arch.nh);
    for (int i = 0; i < NET_MAX_HIDDEN; i++) wr_u32(&w, (uint32_t)n->arch.h[i]);
    wr_u32(&w, n->arch.kind == NET_KIND_WERT ? 0u : NET_POLICY);
    wr_u32(&w, NET_AUX);
    const NetMeta *m = &n->meta;
    wr_u32(&w, m->generation);
    wr_u64(&w, (uint64_t)m->created);
    wr_u64(&w, m->train_examples);
    wr(&w, &m->val_loss, 4); wr(&w, &m->val_policy, 4); wr(&w, &m->val_value, 4); wr(&w, &m->val_aux, 4);
    wr_u32(&w, m->epochs_done);
    wr_u64(&w, m->step);
    char note[96];
    memset(note, 0, sizeof note);
    memcpy(note, m->note, sizeof note - 1);
    wr(&w, note, sizeof note);
    wr_u64(&w, n->nparams);
    wr(&w, n->params, n->nparams * sizeof(float));
    if (with_opt) {
        wr(&w, n->m, n->nparams * sizeof(float));
        wr(&w, n->v, n->nparams * sizeof(float));
    }
    uint64_t h = w.h;
    if (w.ok && fwrite(&h, 8, 1, f) != 1) w.ok = false;
    if (!w.ok) { fs_tmp_discard(f, tmp); set_err(err, cap, "Schreibfehler bei „%s“.", path); return false; }
    if (!fs_tmp_commit(f, tmp, path)) { set_err(err, cap, "Datei „%s“ lässt sich nicht abschließen.", path); return false; }
    return true;
}

typedef struct {
    const uint8_t *p;
    size_t len, pos;
    bool ok;
} Rd;

static void rd(Rd *r, void *out, size_t len) {
    if (!r->ok || r->pos + len > r->len) { r->ok = false; memset(out, 0, len); return; }
    memcpy(out, r->p + r->pos, len);
    r->pos += len;
}
static uint32_t rd_u32(Rd *r) { uint32_t v; rd(r, &v, 4); return v; }
static uint64_t rd_u64(Rd *r) { uint64_t v; rd(r, &v, 8); return v; }

static uint8_t *read_all(const char *path, size_t *len, char *err, size_t cap) {
    long long sz = fs_file_size(path);
    FILE *f = fopen(path, "rb");
    if (!f || sz < 0 || sz > (1LL << 31)) {
        if (f) fclose(f);
        set_err(err, cap, "Datei „%s“ lässt sich nicht lesen.", path);
        return NULL;
    }
    uint8_t *buf = malloc((size_t)sz + 1);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        set_err(err, cap, "Datei „%s“ lässt sich nicht lesen.", path);
        return NULL;
    }
    fclose(f);
    *len = (size_t)sz;
    return buf;
}

typedef struct {
    uint32_t flags;
    NetArch arch;
    NetMeta meta;
    uint64_t nparams;
    size_t data_pos;
} Head;

static bool parse_head(Rd *r, Head *h, char *err, size_t cap) {
    char magic[4];
    rd(r, magic, 4);
    if (!r->ok || memcmp(magic, "WZNN", 4) != 0) { set_err(err, cap, "Keine Modelldatei (Magic „WZNN“ fehlt)."); return false; }
    uint32_t fmt = rd_u32(r), fv = rd_u32(r), fdim = rd_u32(r);
    h->flags = rd_u32(r);
    if (!r->ok) { set_err(err, cap, "Modelldatei abgeschnitten."); return false; }
    if (fmt != NET_FORMAT_VERSION) { set_err(err, cap, "Formatversion %u der Modelldatei wird nicht unterstützt (erwartet %d).", fmt, NET_FORMAT_VERSION); return false; }
    bool wert = (h->flags & 2u) != 0;
    int want_v = wert ? FULL_FEATURE_VERSION : FEATURE_VERSION, want_d = wert ? FULL_FEATURE_DIM : FEATURE_DIM;
    if (fv != 0 && fv != (uint32_t)want_v) { set_err(err, cap, "Merkmalsversion %u passt nicht (dieses Programm: %d).", fv, want_v); return false; }
    if (fv != 0 && fdim != (uint32_t)want_d) { set_err(err, cap, "Merkmalslänge %u passt nicht (erwartet %d).", fdim, want_d); return false; }
    memset(&h->arch, 0, sizeof h->arch);
    h->arch.kind = wert ? NET_KIND_WERT : NET_KIND_POLICY;
    h->arch.in_dim = (int)rd_u32(r);
    uint32_t nh = rd_u32(r);
    for (int i = 0; i < NET_MAX_HIDDEN; i++) {
        uint32_t v = rd_u32(r);
        if (i < (int)nh && i < NET_MAX_HIDDEN) h->arch.h[i] = (int)v;
    }
    uint32_t npol = rd_u32(r), naux = rd_u32(r);
    if (!r->ok || nh > NET_MAX_HIDDEN) { set_err(err, cap, "Architektur in der Modelldatei ungültig."); return false; }
    h->arch.nh = (int)nh;
    if (!arch_valid(&h->arch) || npol != (wert ? 0u : (uint32_t)NET_POLICY) || naux != NET_AUX) { set_err(err, cap, "Architektur in der Modelldatei ungültig."); return false; }
    memset(&h->meta, 0, sizeof h->meta);
    h->meta.generation = rd_u32(r);
    h->meta.created = (int64_t)rd_u64(r);
    h->meta.train_examples = rd_u64(r);
    rd(r, &h->meta.val_loss, 4); rd(r, &h->meta.val_policy, 4); rd(r, &h->meta.val_value, 4); rd(r, &h->meta.val_aux, 4);
    h->meta.epochs_done = rd_u32(r);
    h->meta.step = rd_u64(r);
    rd(r, h->meta.note, 96);
    h->meta.note[95] = 0;
    h->nparams = rd_u64(r);
    h->data_pos = r->pos;
    if (!r->ok) { set_err(err, cap, "Modelldatei abgeschnitten."); return false; }
    return true;
}

static bool check_hash(const uint8_t *buf, size_t len, char *err, size_t cap) {
    if (len < 8) { set_err(err, cap, "Modelldatei abgeschnitten."); return false; }
    uint64_t stored;
    memcpy(&stored, buf + len - 8, 8);
    if (fnv64_update(FNV64_INIT, buf, len - 8) != stored) { set_err(err, cap, "Prüfsumme der Modelldatei stimmt nicht (Datei beschädigt)."); return false; }
    return true;
}

static Net *load_kind_mem(const uint8_t *buf, size_t len, int want_kind, bool *with_opt_out, char *err, size_t cap) {
    if (!buf) { set_err(err, cap, "Keine Modelldaten."); return NULL; }
    Net *net = NULL;
    Rd r = {buf, len >= 8 ? len - 8 : 0, 0, true};
    Head h;
    if (!check_hash(buf, len, err, cap) || !parse_head(&r, &h, err, cap)) goto done;
    if (h.arch.kind != want_kind) {
        if (want_kind == NET_KIND_POLICY) set_err(err, cap, "Das ist ein Wertnetz (Bewertungsnetz), kein Policy-Modell: es lässt sich nicht als Netz oder Prior laden (dafür wert=<modell>).");
        else set_err(err, cap, "Das ist ein Policy-Modell, kein Wertnetz: es lässt sich nicht als wert=<modell> laden (dafür netz oder prior).");
        goto done;
    }
    net = net_create(&h.arch, 1);
    if (!net) { set_err(err, cap, "Netz lässt sich nicht anlegen."); goto done; }
    if (h.nparams != net->nparams) { set_err(err, cap, "Parameterzahl passt nicht zur Architektur."); net_free(net); net = NULL; goto done; }
    bool opt = h.flags & 1u;
    size_t need = (size_t)h.nparams * sizeof(float) * (opt ? 3 : 1);
    if (r.pos + need != r.len) { set_err(err, cap, "Größe der Modelldatei passt nicht."); net_free(net); net = NULL; goto done; }
    memcpy(net->params, buf + r.pos, h.nparams * sizeof(float));
    if (opt) {
        memcpy(net->m, buf + r.pos + h.nparams * sizeof(float), h.nparams * sizeof(float));
        memcpy(net->v, buf + r.pos + 2 * h.nparams * sizeof(float), h.nparams * sizeof(float));
    }
    net->meta = h.meta;
    if (with_opt_out) *with_opt_out = opt;
done:
    return net;
}

static Net *load_kind(const char *path, int want_kind, bool *with_opt_out, char *err, size_t cap) {
    size_t len;
    uint8_t *buf = read_all(path, &len, err, cap);
    if (!buf) return NULL;
    Net *net = load_kind_mem(buf, len, want_kind, with_opt_out, err, cap);
    free(buf);
    return net;
}

Net *net_load(const char *path, bool *with_opt_out, char *err, size_t cap) {
    return load_kind(path, NET_KIND_POLICY, with_opt_out, err, cap);
}

Net *net_load_wert(const char *path, bool *with_opt_out, char *err, size_t cap) {
    return load_kind(path, NET_KIND_WERT, with_opt_out, err, cap);
}

Net *net_load_mem(const void *data, size_t len, bool *with_opt_out, char *err, size_t cap) {
    return load_kind_mem(data, len, NET_KIND_POLICY, with_opt_out, err, cap);
}

Net *net_load_wert_mem(const void *data, size_t len, bool *with_opt_out, char *err, size_t cap) {
    return load_kind_mem(data, len, NET_KIND_WERT, with_opt_out, err, cap);
}

bool net_peek(const char *path, NetArch *arch, NetMeta *meta, char *err, size_t cap) {
    size_t len;
    uint8_t *buf = read_all(path, &len, err, cap);
    if (!buf) return false;
    Rd r = {buf, len >= 8 ? len - 8 : 0, 0, true};
    Head h;
    bool ok = check_hash(buf, len, err, cap) && parse_head(&r, &h, err, cap);
    if (ok) {
        if (arch) *arch = h.arch;
        if (meta) *meta = h.meta;
    }
    free(buf);
    return ok;
}
