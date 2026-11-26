#include "nn/gemm.h"

#include "core/omp_shim.h"
#include <stdlib.h>
#include <string.h>

#ifdef WIZARD_BLAS
#include <cblas.h>
static void set_blas_threads(void) {
#ifdef OPENBLAS_VERSION
    openblas_set_num_threads(omp_get_max_threads() > 0 ? nn_threads() : 1);
#endif
}
#endif

static int g_threads;
#ifdef WIZARD_BLAS
static bool g_use_blas = true;
#else
static bool g_use_blas = false;
#endif

void nn_set_threads(int n) { g_threads = n < 0 ? 0 : n; }
int nn_threads(void) { return g_threads > 0 ? g_threads : omp_get_max_threads(); }

bool gemm_blas_compiled(void) {
#ifdef WIZARD_BLAS
    return true;
#else
    return false;
#endif
}
void gemm_use_blas(bool on) { g_use_blas = on && gemm_blas_compiled(); }
bool gemm_using_blas(void) { return g_use_blas; }

enum { MR = 4, NB = 256, KB = 128 };

/* Registerblock: 4 Zeilen × (2 Vektoren) von C bleiben über alle k im Register. Vektorbreite 16 Float (AVX-512), 8 (AVX2) bzw. 4 (sonst, auch WebAssembly);
 * GCC/Clang-Vektorerweiterung, unausgerichtete Zugriffe über memcpy. */
#if defined(__AVX512F__)
enum { VW = 16 };
typedef float vec __attribute__((vector_size(64)));
#elif defined(__AVX__)
enum { VW = 8 };
typedef float vec __attribute__((vector_size(32)));
#else
enum { VW = 4 };
typedef float vec __attribute__((vector_size(16)));
#endif
enum { TILE = 2 * VW };

/* Als Makros, damit keine Vektoren über Funktionsgrenzen gehen (ABI-Warnung ohne AVX). */
#define VLD(p) ({ vec v_; memcpy(&v_, (p), sizeof v_); v_; })
#define VST(p, v) do { vec t_ = (v); memcpy((p), &t_, sizeof t_); } while (0)

/* C[0..3][0..TILE) += Σ_k A(i+r, k) · B[k][0..TILE) über kl Werte von k. */
static inline void kernel_4xT(int kl, const float *a0, const float *a1, const float *a2, const float *a3, size_t a_cs,
                              const float *B, int ldb, float *c0, float *c1, float *c2, float *c3) {
    vec x00 = VLD(c0), x01 = VLD(c0 + VW), x10 = VLD(c1), x11 = VLD(c1 + VW);
    vec x20 = VLD(c2), x21 = VLD(c2 + VW), x30 = VLD(c3), x31 = VLD(c3 + VW);
    for (int k = 0; k < kl; k++) {
        vec b0 = VLD(B + (size_t)k * ldb), b1 = VLD(B + (size_t)k * ldb + VW);
        float p0 = a0[k * a_cs], p1 = a1[k * a_cs], p2 = a2[k * a_cs], p3 = a3[k * a_cs];
        x00 += p0 * b0; x01 += p0 * b1;
        x10 += p1 * b0; x11 += p1 * b1;
        x20 += p2 * b0; x21 += p2 * b1;
        x30 += p3 * b0; x31 += p3 * b1;
    }
    VST(c0, x00); VST(c0 + VW, x01); VST(c1, x10); VST(c1 + VW, x11);
    VST(c2, x20); VST(c2 + VW, x21); VST(c3, x30); VST(c3 + VW, x31);
}

/* Eine Zeile der C-Kachel: c[0..n) += a · b[0..n) (Reste und einzelne Zeilen). */
#define AXPY4(n, c0, c1, c2, c3, a0, a1, a2, a3, b)  \
    for (int j = 0; j < (n); j++) {                  \
        float bj = (b)[j];                           \
        (c0)[j] += (a0) * bj;                        \
        (c1)[j] += (a1) * bj;                        \
        (c2)[j] += (a2) * bj;                        \
        (c3)[j] += (a3) * bj;                        \
    }

static void nn_rows(int i0, int i1, int N, int K, const float *A, int a_rs, int a_cs, const float *B, int ldb,
                    float *C, int ldc, bool acc) {
    if (!acc)
        for (int i = i0; i < i1; i++) memset(C + (size_t)i * ldc, 0, sizeof(float) * (size_t)N);
    for (int jb = 0; jb < N; jb += NB) {
        int nl = N - jb < NB ? N - jb : NB;
        int ntile = nl / TILE * TILE;   /* Spalten, die der Registerblock abdeckt */
        for (int kb = 0; kb < K; kb += KB) {
            int kl = K - kb < KB ? K - kb : KB;
            int i = i0;
            for (; i + MR <= i1; i += MR) {
                float *c0 = C + (size_t)(i + 0) * ldc + jb, *c1 = C + (size_t)(i + 1) * ldc + jb;
                float *c2 = C + (size_t)(i + 2) * ldc + jb, *c3 = C + (size_t)(i + 3) * ldc + jb;
                const float *a0p = A + (size_t)(i + 0) * a_rs + (size_t)kb * a_cs, *a1p = A + (size_t)(i + 1) * a_rs + (size_t)kb * a_cs;
                const float *a2p = A + (size_t)(i + 2) * a_rs + (size_t)kb * a_cs, *a3p = A + (size_t)(i + 3) * a_rs + (size_t)kb * a_cs;
                const float *Bk = B + (size_t)kb * ldb + jb;
                for (int j = 0; j < ntile; j += TILE)
                    kernel_4xT(kl, a0p, a1p, a2p, a3p, (size_t)a_cs, Bk + j, ldb, c0 + j, c1 + j, c2 + j, c3 + j);
                int rest = nl - ntile;
                if (rest > 0) {
                    float *restrict r0 = c0 + ntile, *restrict r1 = c1 + ntile, *restrict r2 = c2 + ntile, *restrict r3 = c3 + ntile;
                    for (int k = 0; k < kl; k++) {
                        const float *restrict b = Bk + (size_t)k * ldb + ntile;
                        float p0 = a0p[(size_t)k * a_cs], p1 = a1p[(size_t)k * a_cs], p2 = a2p[(size_t)k * a_cs], p3 = a3p[(size_t)k * a_cs];
                        AXPY4(rest, r0, r1, r2, r3, p0, p1, p2, p3, b)
                    }
                }
            }
            for (; i < i1; i++) {
                float *restrict c = C + (size_t)i * ldc + jb;
                const float *ap = A + (size_t)i * a_rs;
                for (int k = kb; k < kb + kl; k++) {
                    const float *restrict b = B + (size_t)k * ldb + jb;
                    float a = ap[(size_t)k * a_cs];
                    for (int j = 0; j < nl; j++) c[j] += a * b[j];
                }
            }
        }
    }
}

static int row_chunk(int M, int nt) {
    int per = (M + nt - 1) / nt;
    per = (per + MR - 1) / MR * MR;
    if (per < MR) per = MR;
    if (per > 64) per = 64;
    return per;
}

void gemm_own_nn(int M, int N, int K, const float *A, int a_rs, int a_cs, const float *B, int ldb, float *C, int ldc,
                 bool acc) {
    if (M <= 0 || N <= 0) return;
    int nt = nn_threads();
    int chunk = row_chunk(M, nt);
    int nchunks = (M + chunk - 1) / chunk;
    bool par = nt > 1 && nchunks > 1 && (double)M * N * K > 2e5;
#pragma omp parallel for schedule(static) num_threads(nt) if (par)
    for (int c = 0; c < nchunks; c++) {
        int i0 = c * chunk, i1 = i0 + chunk < M ? i0 + chunk : M;
        nn_rows(i0, i1, N, K, A, a_rs, a_cs, B, ldb, C, ldc, acc);
    }
}

static void nt_rows(int i0, int i1, int N, int K, const float *A, int lda, const float *B, int ldb, float *C, int ldc,
                    bool acc) {
    for (int i = i0; i < i1; i++) {
        const float *restrict a = A + (size_t)i * lda;
        int j = 0;
        for (; j + 4 <= N; j += 4) {
            const float *restrict b0 = B + (size_t)(j + 0) * ldb, *restrict b1 = B + (size_t)(j + 1) * ldb;
            const float *restrict b2 = B + (size_t)(j + 2) * ldb, *restrict b3 = B + (size_t)(j + 3) * ldb;
            float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
#pragma omp simd reduction(+ : s0, s1, s2, s3)
            for (int k = 0; k < K; k++) {
                float av = a[k];
                s0 += av * b0[k];
                s1 += av * b1[k];
                s2 += av * b2[k];
                s3 += av * b3[k];
            }
            float *c = C + (size_t)i * ldc + j;
            if (acc) { c[0] += s0; c[1] += s1; c[2] += s2; c[3] += s3; }
            else { c[0] = s0; c[1] = s1; c[2] = s2; c[3] = s3; }
        }
        for (; j < N; j++) {
            const float *restrict b = B + (size_t)j * ldb;
            float s = 0;
#pragma omp simd reduction(+ : s)
            for (int k = 0; k < K; k++) s += a[k] * b[k];
            float *c = C + (size_t)i * ldc + j;
            *c = acc ? *c + s : s;
        }
    }
}

static _Thread_local float *tl_bt;
static _Thread_local size_t tl_bt_cap;

void gemm_own_nt(int M, int N, int K, const float *A, int lda, const float *B, int ldb, float *C, int ldc, bool acc) {
    if (M <= 0 || N <= 0) return;
    int nt = nn_threads();
    size_t need = (size_t)N * (size_t)K;
    if (M >= 16 && K >= 16 && need <= ((size_t)1 << 26)) {
        /* Viele Zeilen: B einmal transponieren (K×N) und den schnellen Registerblock-Kern benutzen. */
        if (tl_bt_cap < need) {
            float *nb = realloc(tl_bt, need * sizeof(float));
            if (nb) { tl_bt = nb; tl_bt_cap = need; }
        }
        if (tl_bt_cap >= need) {
            float *BT = tl_bt;
            enum { TB = 32 };
            int nkb = (K + TB - 1) / TB;
            bool par = nt > 1 && need > 200000;
#pragma omp parallel for schedule(static) num_threads(nt) if (par)
            for (int kb = 0; kb < nkb; kb++) {
                int k0 = kb * TB, k1 = k0 + TB < K ? k0 + TB : K;
                for (int j0 = 0; j0 < N; j0 += TB) {
                    int j1 = j0 + TB < N ? j0 + TB : N;
                    for (int j = j0; j < j1; j++)
                        for (int k = k0; k < k1; k++) BT[(size_t)k * N + j] = B[(size_t)j * ldb + k];
                }
            }
            gemm_own_nn(M, N, K, A, lda, 1, BT, N, C, ldc, acc);
            return;
        }
    }
    bool par = nt > 1 && M > 1 && (double)M * N * K > 2e5;
#pragma omp parallel for schedule(static) num_threads(nt) if (par)
    for (int i = 0; i < M; i++) nt_rows(i, i + 1, N, K, A, lda, B, ldb, C, ldc, acc);
}

void gemm_nn(int M, int N, int K, const float *A, int a_rs, int a_cs, const float *B, int ldb, float *C, int ldc,
             bool acc) {
#ifdef WIZARD_BLAS
    if (g_use_blas && (a_cs == 1 || a_rs == 1)) {
        set_blas_threads();
        bool tr = a_cs != 1;
        cblas_sgemm(CblasRowMajor, tr ? CblasTrans : CblasNoTrans, CblasNoTrans, M, N, K, 1.0f, A, tr ? a_cs : a_rs,
                    B, ldb, acc ? 1.0f : 0.0f, C, ldc);
        return;
    }
#endif
    gemm_own_nn(M, N, K, A, a_rs, a_cs, B, ldb, C, ldc, acc);
}

void gemm_nt(int M, int N, int K, const float *A, int lda, const float *B, int ldb, float *C, int ldc, bool acc) {
#ifdef WIZARD_BLAS
    if (g_use_blas) {
        set_blas_threads();
        cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasTrans, M, N, K, 1.0f, A, lda, B, ldb, acc ? 1.0f : 0.0f, C, ldc);
        return;
    }
#endif
    gemm_own_nt(M, N, K, A, lda, B, ldb, C, ldc, acc);
}
