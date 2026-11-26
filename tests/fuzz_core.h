/* Fuzzer für den Regelkern: Zufallsbot auf allen Plätzen, Invarianten nach jeder Aktion.
 * Benutzt von tests/test_fuzz.c und den anderen Fuzz-Tests.
 *
 * Geprüft wird nach jeder Aktion (round_validate): jede der 67 Karten genau an einem Ort (Hand, Stapel,
 * Trumpfposition, laufender Stich, gespielt, aus dem Spiel), Handgrößen, Stiche + Bombenstiche = gespielte
 * Stiche, offene Entscheidung ⇒ legale Aktionen nicht leer. Dazu: Legalitätsliste sortiert/eindeutig,
 * Index-Kodierung stimmt, round_is_legal stimmt mit der Liste überein, Determinismus (gleicher Seed ⇒
 * dieselbe Partie, Aktion für Aktion).
 * Dazu für jeden Spieler ein InfoState, der nur Ereignisse in seiner Sicht (event_view_for) sieht: nach jedem
 * Ereignis muss infostate_consistent_with(Wahrheit) gelten und die eigenen legalen Aktionen müssen mit denen
 * im echten Zustand übereinstimmen. */
#ifndef WIZARD_TESTS_FUZZ_CORE_H
#define WIZARD_TESTS_FUZZ_CORE_H

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "bots/random_policy.h"
#include "core/infostate.h"
#include "core/round.h"
#include "notation/round_notation.h"

typedef struct {
    uint64_t rounds, actions, bomb_tricks, clouds, jugglers, werewolves, voids, known_cards;
} FuzzStats;

static inline uint64_t fuzz_round_seed(uint64_t seed, uint64_t i) {
    uint64_t s = seed + i * 0x9E3779B97F4A7C15ULL;
    return splitmix64_next(&s);
}

static inline bool fuzz_chance(Rng *rng, int percent) { return (int)rng_below(rng, 100) < percent; }

/* Zufällige Konfiguration; die Standardwerte kommen am häufigsten vor. */
static inline void fuzz_config(Rng *rng, RuleConfig *cfg, int *round, int *dealer) {
    int n = MIN_PLAYERS + (int)rng_below(rng, 4);
    *cfg = rule_config_default(n);
    if (!fuzz_chance(rng, 80)) cfg->special_mask = (uint8_t)rng_below(rng, 128);
    cfg->house_rule = fuzz_chance(rng, 75);
    cfg->dealer_may_pick_no_trump = fuzz_chance(rng, 25);
    cfg->cloud_suit_any = fuzz_chance(rng, 80);
    cfg->cloud_keeps_house_rule = fuzz_chance(rng, 25);
    cfg->bomb_lead_binds_suit = fuzz_chance(rng, 25);
    cfg->cloud_before_juggler = fuzz_chance(rng, 25);
    *round = 1 + (int)rng_below(rng, (uint64_t)rounds_for_players(n));
    *dealer = (int)rng_below(rng, (uint64_t)n);
}

enum { FUZZ_TRACE_MAX = 256 };

static inline void fuzz_report(FILE *out, const char *what, uint64_t round_seed, const RuleConfig *cfg,
                               int round, int dealer, const RoundState *s, const int *trace, int n_trace) {
    fprintf(out, "FUZZ-FEHLER: %s\n", what);
    fprintf(out, "  Runden-Seed: %" PRIu64 "  (nachspielen: ./build/release/tests/fuzz 1 %" PRIu64 " exact)\n",
            round_seed, round_seed);
    fprintf(out, "  Konfig: Spieler %d, Runde %d, Geber %d, Maske 0x%02x, Hausregel %d, A-01 %d, A-02 %d, "
                 "A-04 %d, A-05 %d, Wolke-vor-Jongleur %d\n",
            cfg->players, round, dealer, cfg->special_mask, cfg->house_rule, cfg->dealer_may_pick_no_trump,
            cfg->cloud_suit_any, cfg->cloud_keeps_house_rule, cfg->bomb_lead_binds_suit,
            cfg->cloud_before_juggler);
    fprintf(out, "  Aktionen (Index):");
    for (int i = 0; i < n_trace; i++) fprintf(out, " %d", trace[i]);
    fprintf(out, "\n");
    if (s) round_print(s, out);
}

/* Prüft alle InfoStates gegen die Wahrheit; NULL bei Erfolg, sonst Fehlertext (und *bad = Spieler). */
static inline const char *fuzz_check_info(const InfoState *is, const RoundState *s, int *bad) {
    Action legal[MAX_LEGAL_ACTIONS], own[MAX_LEGAL_ACTIONS];
    for (int p = 0; p < s->cfg.players; p++) {
        *bad = p;
        if (!infostate_consistent_with(&is[p], s)) return "InfoState passt nicht zur Wahrheit";
        int nown = infostate_legal_own_actions(&is[p], own);
        if (round_is_over(s) || s->current != p) {
            if (nown != 0) return "InfoState liefert legale Aktionen, obwohl der Spieler nicht am Zug ist";
        } else {
            int n = round_legal_actions(s, legal);
            if (n != nown) return "legale Aktionen im InfoState: Anzahl abweichend";
            for (int i = 0; i < n; i++)
                if (!action_equal(legal[i], own[i])) return "legale Aktionen im InfoState abweichend";
        }
    }
    return NULL;
}

static inline void fuzz_mix(uint64_t *h, uint64_t v) {
    *h ^= v;
    *h *= 0x100000001B3ULL; /* FNV-1a-artig */
}

/* Eine Runde mit Seed. check = Invarianten prüfen (erster Durchlauf); sonst nur Hash bilden (Determinismus).
 * Gibt 0 bei Erfolg zurück, sonst 1 (Bericht nach `out`). */
static inline int fuzz_pass(uint64_t round_seed, bool check, uint64_t *hash, FuzzStats *st, FILE *out) {
    Rng rng, crng; /* crng: Zufall nur für die Prüfungen, damit der Partieverlauf nicht davon abhängt */
    rng_seed(&rng, round_seed);
    rng_seed(&crng, round_seed ^ 0xA5A5A5A5DEADBEEFULL);
    RuleConfig cfg;
    int round, dealer;
    fuzz_config(&rng, &cfg, &round, &dealer);

    int trace[FUZZ_TRACE_MAX], n_trace = 0;
    RoundState s;
    SetupStatus ss = round_init(&s, &cfg, round, dealer, &rng);
    if (ss != SETUP_OK) {
        if (check) fuzz_report(out, setup_strerror(ss), round_seed, &cfg, round, dealer, NULL, trace, 0);
        return 1;
    }
    uint64_t h = 0xCBF29CE484222325ULL;
    const char *err = check ? round_validate(&s) : NULL;
    InfoState info[MAX_PLAYERS];
    if (check && !err) {
        for (int p = 0; p < cfg.players; p++)
            if (!infostate_from_round(&info[p], &s, p)) err = "infostate_from_round schlägt fehl";
        int bad;
        if (!err) err = fuzz_check_info(info, &s, &bad);
    }
    if (err) {
        fuzz_report(out, err, round_seed, &cfg, round, dealer, &s, trace, 0);
        return 1;
    }
    if (st && s.werewolf_player != NO_PLAYER) st->werewolves++;

    while (!round_is_over(&s)) {
        Action legal[MAX_LEGAL_ACTIONS];
        int n = round_legal_actions(&s, legal);
        if (n <= 0) {
            fuzz_report(out, "Entscheidung offen, aber keine legale Aktion", round_seed, &cfg, round, dealer,
                        &s, trace, n_trace);
            return 1;
        }
        if (check) {
            const char *bad = NULL;
            if (n > MAX_LEGAL_ACTIONS) bad = "mehr legale Aktionen als MAX_LEGAL_ACTIONS";
            for (int i = 0; !bad && i < n; i++) {
                int idx = action_to_index(legal[i]);
                if (idx < 0) bad = "legale Aktion ohne Index";
                else if (!action_equal(action_from_index(idx), legal[i])) bad = "Index nicht umkehrbar";
                else if (i > 0 && idx <= action_to_index(legal[i - 1])) bad = "Liste nicht aufsteigend/eindeutig";
                else if (!round_is_legal(&s, legal[i])) bad = "round_is_legal lehnt Listenaktion ab";
            }
            /* Zufällige Indizes: round_is_legal ⇔ in der Liste (Vertreter). */
            for (int k = 0; !bad && k < 3; k++) {
                Action a = action_from_index((int)rng_below(&crng, NUM_ACTIONS));
                Action c = action_canonical(a);
                bool in_list = false;
                for (int i = 0; i < n; i++)
                    if (action_equal(legal[i], c)) in_list = true;
                if (round_is_legal(&s, a) != in_list) bad = "round_is_legal passt nicht zur Liste";
            }
            if (bad) {
                fuzz_report(out, bad, round_seed, &cfg, round, dealer, &s, trace, n_trace);
                return 1;
            }
        }
        Action a = legal[n == 1 ? 0 : (int)rng_below(&rng, (uint64_t)n)];
        int idx = action_to_index(a);
        if (n_trace < FUZZ_TRACE_MAX) trace[n_trace++] = idx;
        fuzz_mix(&h, (uint64_t)idx);
        RoundEvent ev;
        int actor = s.current;
        round_apply_ev(&s, a, &ev);
        if (st) {
            st->actions++;
            if (ev.trick_done && ev.trick_bombed) st->bomb_tricks++;
            if (ev.cloud_in_trick) st->clouds++;
            if (ev.juggler_in_trick) st->jugglers++;
        }
        if (check) {
            err = round_validate(&s);
            if (!err && ev.actor != actor) err = "Ereignis: falscher Spieler";
            for (int p = 0; !err && p < cfg.players; p++) {
                RoundEvent view;
                event_view_for(&ev, p, &view);
                char why[160];
                if (!infostate_check_event(&info[p], &view, why, sizeof why)) {
                    fprintf(out, "  Spieler %d lehnt Ereignis ab: %s\n", p, why);
                    err = "InfoState lehnt ein wahres Ereignis ab";
                } else if (!infostate_observe(&info[p], &view)) {
                    err = "infostate_observe schlägt fehl";
                }
            }
            if (!err) {
                int bad;
                err = fuzz_check_info(info, &s, &bad);
                if (err) {
                    fprintf(out, "  Betroffen: Spieler %d\n", bad);
                    infostate_print(&info[bad], out);
                }
            }
            if (!err && st)
                for (int p = 0; p < cfg.players; p++) {
                    if (info[p].void_suits[(p + 1) % cfg.players]) st->voids++;
                    st->known_cards += (uint64_t)cs_count(info[p].known[(p + 1) % cfg.players]);
                }
            if (err) {
                fuzz_report(out, err, round_seed, &cfg, round, dealer, &s, trace, n_trace);
                return 1;
            }
        }
    }
    int sc[MAX_PLAYERS];
    round_scores(&s, sc);
    for (int p = 0; p < cfg.players; p++) {
        fuzz_mix(&h, (uint64_t)(int64_t)sc[p]);
        fuzz_mix(&h, s.tricks_won[p]);
    }
    fuzz_mix(&h, s.bomb_tricks);
    if (st) st->rounds++;
    if (check) {
        int won = 0;
        for (int p = 0; p < cfg.players; p++) {
            won += s.tricks_won[p];
            if (s.hands[p] != CARDSET_EMPTY) {
                fuzz_report(out, "Runde vorbei, aber Hand nicht leer", round_seed, &cfg, round, dealer, &s,
                            trace, n_trace);
                return 1;
            }
        }
        if (won + s.bomb_tricks != round) {
            fuzz_report(out, "Stiche + Bombenstiche != Rundennummer am Ende", round_seed, &cfg, round, dealer,
                        &s, trace, n_trace);
            return 1;
        }
    }
    *hash = h;
    return 0;
}

/* Eine Runde: Invarianten + Determinismus (zweiter Durchlauf mit demselben Seed muss denselben Hash liefern). */
static inline int fuzz_one(uint64_t round_seed, FuzzStats *st, FILE *out) {
    uint64_t h1 = 0, h2 = 0;
    if (fuzz_pass(round_seed, true, &h1, st, out)) return 1;
    if (fuzz_pass(round_seed, false, &h2, NULL, out)) return 1;
    if (h1 != h2) {
        fprintf(out, "FUZZ-FEHLER: Determinismus verletzt (Seed %" PRIu64 ")\n", round_seed);
        return 1;
    }
    return 0;
}

/* `rounds` Runden ab `seed`; exact: `seed` ist selbst der Runden-Seed (zum Nachspielen). 0 = ok. */
static inline int fuzz_run(uint64_t rounds, uint64_t seed, bool exact, int threads, FILE *out, FuzzStats *total) {
    memset(total, 0, sizeof *total);
    volatile int failed = 0;
    if (threads <= 1) {
        for (uint64_t i = 0; i < rounds && !failed; i++)
            failed = fuzz_one(exact ? seed : fuzz_round_seed(seed, i), total, out);
        return failed;
    }
#ifdef _OPENMP
#pragma omp parallel num_threads(threads)
    {
        FuzzStats local;
        memset(&local, 0, sizeof local);
#pragma omp for schedule(static)
        for (int64_t i = 0; i < (int64_t)rounds; i++) {
            if (failed) continue;
            if (fuzz_one(exact ? seed : fuzz_round_seed(seed, (uint64_t)i), &local, out)) failed = 1;
        }
#pragma omp critical
        {
            total->rounds += local.rounds;
            total->actions += local.actions;
            total->bomb_tricks += local.bomb_tricks;
            total->clouds += local.clouds;
            total->jugglers += local.jugglers;
            total->werewolves += local.werewolves;
            total->voids += local.voids;
            total->known_cards += local.known_cards;
        }
    }
#endif
    return failed;
}

#endif
