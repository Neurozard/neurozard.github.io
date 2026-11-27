/* Mini-Testframework, nur libc.
 *
 * Verwendung:
 *   #include "test.h"
 *   TEST(name, "R-02") { CHECK(1 + 1 == 2); CHECK_EQ_INT(x, 3); }
 *   int main(void) { RUN(name); return test_report(); }
 *
 * Jeder Test nennt die Regel- oder Eigenschafts-ID, auf die er sich bezieht (RULES.md).
 * Ein fehlgeschlagener CHECK bricht den Test nicht ab, er wird gezählt und gemeldet.
 */
#ifndef WIZARD_TEST_H
#define WIZARD_TEST_H

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Testumfang: `make test` läuft klein (Ziel < 30 s), `make check` setzt WIZARD_CHECK=1 und läuft voll (etwa 2 min). */
static inline int test_full(void) {
    const char *v = getenv("WIZARD_CHECK");
    return v && v[0] && v[0] != '0';
}
/* `full` im großen Lauf, sonst `small`. */
static inline long test_n(long full, long small) { return test_full() ? full : small; }

static int test_checks_failed_total;
static int test_checks_total;
static int test_cases_failed;
static int test_cases_total;
static int test_current_failed;

#define TEST(name, rule)                                                        \
    static void name(void);                                                     \
    static const char *const name##__rule = (rule);                             \
    static void name(void)

#define RUN(name) test_run_one(#name, name##__rule, name)

static inline void test_run_one(const char *name, const char *rule, void (*fn)(void)) {
    test_current_failed = 0;
    test_cases_total++;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    fn();
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const char *tv = getenv("WIZARD_TEST_TIMES");   /* WIZARD_TEST_TIMES=1: Laufzeit je Test anhängen */
    char tm[40] = "";
    if (tv && tv[0] && tv[0] != '0') snprintf(tm, sizeof tm, "  (%.2f s)", (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-9);
    if (test_current_failed) {
        test_cases_failed++;
        printf("  FAIL  [%s] %s%s\n", rule, name, tm);
    } else {
        printf("  ok    [%s] %s%s\n", rule, name, tm);
    }
}

static inline int test_report(void) {
    printf("  %d/%d Tests ok, %d/%d Prüfungen fehlgeschlagen\n",
           test_cases_total - test_cases_failed, test_cases_total,
           test_checks_failed_total, test_checks_total);
    return test_cases_failed ? 1 : 0;
}

#define TEST_FAIL_AT(...)                                                       \
    do {                                                                        \
        test_checks_failed_total++;                                             \
        test_current_failed = 1;                                                \
        printf("    %s:%d: ", __FILE__, __LINE__);                              \
        printf(__VA_ARGS__);                                                    \
        printf("\n");                                                           \
    } while (0)

#define CHECK(cond)                                                             \
    do {                                                                        \
        test_checks_total++;                                                    \
        if (!(cond)) TEST_FAIL_AT("CHECK(%s)", #cond);                          \
    } while (0)

#define CHECK_EQ_INT(a, b)                                                      \
    do {                                                                        \
        long long test_a_ = (long long)(a), test_b_ = (long long)(b);           \
        test_checks_total++;                                                    \
        if (test_a_ != test_b_)                                                 \
            TEST_FAIL_AT("%s == %s  (%lld != %lld)", #a, #b, test_a_, test_b_); \
    } while (0)

#define CHECK_EQ_U64(a, b)                                                      \
    do {                                                                        \
        uint64_t test_a_ = (uint64_t)(a), test_b_ = (uint64_t)(b);              \
        test_checks_total++;                                                    \
        if (test_a_ != test_b_)                                                 \
            TEST_FAIL_AT("%s == %s  (%" PRIu64 " != %" PRIu64 ")", #a, #b,      \
                         test_a_, test_b_);                                     \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                      \
    do {                                                                        \
        const char *test_a_ = (a), *test_b_ = (b);                              \
        test_checks_total++;                                                    \
        if (!test_a_ || !test_b_ || strcmp(test_a_, test_b_) != 0)              \
            TEST_FAIL_AT("%s == %s  (\"%s\" != \"%s\")", #a, #b,                \
                         test_a_ ? test_a_ : "(null)",                          \
                         test_b_ ? test_b_ : "(null)");                         \
    } while (0)

#endif
