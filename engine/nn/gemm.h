/* Matrixmultiplikation für die Netz-Bibliothek.
 *
 * Zeilenweise abgelegte float32-Matrizen. Zwei eigene, cache-geblockte Kerne, die der Compiler vektorisiert
 * (AVX-512 oder AVX2 je nach -march=native), und optional OpenBLAS (`make USE_OPENBLAS=1`, Makro WIZARD_BLAS).
 *
 * Determinismus: Jedes Element von C wird von genau einem Thread in fester Reihenfolge der Summanden berechnet.
 * Das Ergebnis der eigenen Kerne hängt deshalb NICHT von der Threadzahl ab (nur von Compiler und Vektorbreite);
 * für OpenBLAS gilt das nicht zwingend. */
#ifndef WIZARD_NN_GEMM_H
#define WIZARD_NN_GEMM_H

#include <stdbool.h>

/* Threads für die Matrixkerne und alle elementweisen Schleifen der Bibliothek; 0 = alle (omp_get_max_threads). */
void nn_set_threads(int n);
int nn_threads(void);

/* C(M×N) [+]= A(M×K) · B(K×N). A(i,k) = A[i·a_rs + k·a_cs] (a_cs = 1: gewöhnlich, a_rs = 1: transponiert),
 * B zeilenweise mit Zeilenabstand ldb, C mit ldc. acc = false überschreibt C. */
void gemm_own_nn(int M, int N, int K, const float *A, int a_rs, int a_cs, const float *B, int ldb, float *C, int ldc,
                 bool acc);
/* C(M×N) [+]= A(M×K) · Bᵀ mit B als (N×K)-Matrix (Zeilenabstand ldb), A mit Zeilenabstand lda. */
void gemm_own_nt(int M, int N, int K, const float *A, int lda, const float *B, int ldb, float *C, int ldc, bool acc);

/* Mit OpenBLAS übersetzt? (Makro WIZARD_BLAS) */
bool gemm_blas_compiled(void);
/* Standard der Dispatcher: true, wenn mit OpenBLAS übersetzt. Ohne OpenBLAS bleibt es false. */
void gemm_use_blas(bool on);
bool gemm_using_blas(void);

void gemm_nn(int M, int N, int K, const float *A, int a_rs, int a_cs, const float *B, int ldb, float *C, int ldc,
             bool acc);
void gemm_nt(int M, int N, int K, const float *A, int lda, const float *B, int ldb, float *C, int ldc, bool acc);

#endif
