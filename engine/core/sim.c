#include "core/sim.h"

#include <string.h>

uint64_t sim_round_seed(uint64_t deal_seed, int round) {
    uint64_t x = deal_seed ^ ((uint64_t)round * 0x9E3779B97F4A7C15ULL);
    return splitmix64_next(&x);
}

SetupStatus sim_init(Sim *s, const RuleConfig *cfg, int first_dealer, uint64_t deal_seed, unsigned tracked) {
    memset(s, 0, sizeof *s);
    SetupStatus st = game_init(&s->g, cfg, first_dealer);
    s->deal_seed = deal_seed;
    s->tracked = tracked;
    return st;
}

bool sim_start_round(Sim *s) {
    Rng rng;
    rng_seed(&rng, sim_round_seed(s->deal_seed, s->g.round_index + 1));
    if (game_start_round(&s->g, &s->r, &rng) != SETUP_OK) return false;
    for (int p = 0; p < s->g.cfg.players; p++)
        if (((s->tracked >> p) & 1) && !infostate_from_round(&s->info[p], &s->r, p)) return false;
    s->in_round = true;
    return true;
}

bool sim_step(Sim *s, Action a, RoundEvent *ev_out) {
    RoundEvent ev;
    round_apply_ev(&s->r, a, &ev);
    if (ev_out) *ev_out = ev;
    bool ok = true;
    for (int p = 0; p < s->g.cfg.players; p++) {
        if (!((s->tracked >> p) & 1)) continue;
        RoundEvent view;
        event_view_for(&ev, p, &view);
        if (!infostate_observe(&s->info[p], &view)) ok = false;
    }
    return ok;
}

void sim_finish_round(Sim *s) {
    game_finish_round(&s->g, &s->r);
    s->in_round = false;
}
