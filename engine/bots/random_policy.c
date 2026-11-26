#include "bots/random_policy.h"

#include <assert.h>

Action random_policy(const RoundState *s, Rng *rng) {
    Action legal[MAX_LEGAL_ACTIONS];
    int n = round_legal_actions(s, legal);
    assert(n > 0);
    return legal[n == 1 ? 0 : (int)rng_below(rng, (uint64_t)n)];
}

int random_play_round(RoundState *s, Rng *rng) {
    int count = 0;
    while (!round_is_over(s)) {
        round_apply(s, random_policy(s, rng));
        count++;
    }
    return count;
}

void random_play_game(GameState *g, Rng *rng) {
    RoundState r;
    while (!game_is_over(g)) {
        SetupStatus st = game_start_round(g, &r, rng);
        assert(st == SETUP_OK);
        (void)st;
        random_play_round(&r, rng);
        game_finish_round(g, &r);
    }
}
