/* OpenMP oder Ersatz für Builds ohne -fopenmp (WebAssembly ohne Threads): ein Thread, Pragmas werden ignoriert.
 * Die Ergebnisse der Engine hängen nicht von der Threadzahl ab, daher spielt der Ersatz bitgleich. */
#ifndef WIZARD_CORE_OMP_SHIM_H
#define WIZARD_CORE_OMP_SHIM_H

#ifdef _OPENMP
#include <omp.h>
#else
static inline int omp_get_thread_num(void) { return 0; }
static inline int omp_get_num_threads(void) { return 1; }
static inline int omp_get_max_threads(void) { return 1; }
static inline void omp_set_num_threads(int n) { (void)n; }
#endif

#endif
