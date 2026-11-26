/* Kleine Fuzz-Version für `make test` (Debug, ASan/UBSan); `make check` läuft größer. */
#include "fuzz_core.h"
#include "test.h"

TEST(fuzz_invariants_10k_rounds, "R-31/I-07") {
    FuzzStats st;
    int failed = fuzz_run((uint64_t)test_n(10000, 2000), 12345, false, 1, stdout, &st);
    CHECK_EQ_INT(failed, 0);
    CHECK_EQ_U64(st.rounds, (uint64_t)test_n(10000, 2000));
    CHECK(st.actions > (uint64_t)test_n(100000, 20000));
    /* Die Sonderfälle kommen im Fuzzing wirklich vor. */
    CHECK(st.bomb_tricks > 0);
    CHECK(st.jugglers > 0);
    CHECK(st.clouds > 0);
    CHECK(st.werewolves > 0);
    /* … und der InfoState hat dabei wirklich etwas abgeleitet. */
    CHECK(st.voids > 0);
    CHECK(st.known_cards > 0);
    printf("    %" PRIu64 " Aktionen, Bomben %" PRIu64 ", Jongleur %" PRIu64 ", Wolke %" PRIu64
           ", Werwolf %" PRIu64 "\n", st.actions, st.bomb_tricks, st.jugglers, st.clouds, st.werewolves);
}

TEST(fuzz_exact_seed_replays_same_round, "R-04") {
    /* Ein Runden-Seed ergibt immer dieselbe Partie (Hash identisch). */
    for (uint64_t seed = 1; seed <= (uint64_t)test_n(200, 40); seed++) {
        uint64_t h1 = 0, h2 = 0;
        CHECK_EQ_INT(fuzz_pass(seed, false, &h1, NULL, stdout), 0);
        CHECK_EQ_INT(fuzz_pass(seed, false, &h2, NULL, stdout), 0);
        CHECK_EQ_U64(h1, h2);
    }
}

int main(void) {
    RUN(fuzz_invariants_10k_rounds);
    RUN(fuzz_exact_seed_replays_same_round);
    return test_report();
}
