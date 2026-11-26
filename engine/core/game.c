#include "core/game.h"

#include <assert.h>
#include <string.h>

SetupStatus game_init(GameState *g, const RuleConfig *cfg, int first_dealer) {
    if (!g || !cfg) return SETUP_ERR_NULL;
    if (cfg->players < MIN_PLAYERS || cfg->players > MAX_PLAYERS || (cfg->special_mask & ~SPECIAL_MASK_ALL))
        return SETUP_ERR_PLAYERS;
    if (first_dealer < 0 || first_dealer >= cfg->players) return SETUP_ERR_DEALER;
    memset(g, 0, sizeof *g);
    g->cfg = *cfg;
    g->rounds_total = (uint8_t)rounds_for_players(cfg->players);
    g->dealer = (uint8_t)first_dealer;
    return SETUP_OK;
}

bool game_is_over(const GameState *g) { return g->round_index >= g->rounds_total; }

SetupStatus game_start_round(const GameState *g, RoundState *r, Rng *rng) {
    if (!g || !r || !rng) return SETUP_ERR_NULL;
    if (game_is_over(g)) return SETUP_ERR_ROUND;
    return round_init(r, &g->cfg, g->round_index + 1, g->dealer, rng);
}

void game_finish_round(GameState *g, const RoundState *r) {
    assert(round_is_over(r) && r->round == g->round_index + 1);
    int sc[MAX_PLAYERS];
    round_scores(r, sc);
    for (int p = 0; p < g->cfg.players; p++) g->points[p] = (int16_t)(g->points[p] + sc[p]);
    g->round_index++;
    g->dealer = (uint8_t)((g->dealer + 1) % g->cfg.players);
}

unsigned game_winner_mask(const GameState *g) {
    int best = g->points[0];
    for (int p = 1; p < g->cfg.players; p++)
        if (g->points[p] > best) best = g->points[p];
    unsigned m = 0;
    for (int p = 0; p < g->cfg.players; p++)
        if (g->points[p] == best) m |= 1u << p;
    return m;
}
