#define _POSIX_C_SOURCE 200809L
#include "bots/search.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core/omp_shim.h"

#include "bots/heuristic.h"
#include "bots/netmodel.h"
#include "bots/wertmodel.h"

SearchParams search_params_default(void) {
    SearchParams p;
    memset(&p, 0, sizeof p);
    p.samples = 400;
    p.time_ms = 500;
    p.min_samples = 24;
    p.max_samples = 100000;
    p.hurry_samples = 150; /* „beeilen“: gemessen (wasm/vergleich.c eile, 200 Entscheidungen, 500 ms als Maßstab) 90 % gleiche Wahl, Verlust
                              0,08 Punkte je Entscheidung (100 Welten: 0,19; 200: 0,07), WASM+SIMD höchstens 58 ms */
    p.objective = SEARCH_OWN;
    p.weight_bids = false;
    p.weight_pool = 4;
    p.weight_sigma = 1.2;
    p.realistic_bids = true;   /* Rollout-Gebote wie der echte Heuristik-Bot (gemessen bei 6 Spielern ≈ +2,7 Punkte/Runde gegenüber Orakel-Geboten) */
    p.rollout_eps = 0.0;
    p.prior_bonus = 0.0;
    p.prior_model = NULL;
    p.prior_k = 4;
    p.prior_mass = 0.9;
    p.wert_model = NULL;
    p.wert_k = 1;
    p.wert_phases = SEARCH_PHASE_PLAY;   /* gemessen: Wertnetz bei Ansagen schadet bei 5–6 Spielern (zu hohe Ansagen), im Kartenspiel nie */
    p.wert_rest = 3;   /* Offline-Vergleich: ab 2 oder 3 offenen Stichen gleich genau, der kurze Rollout ist billiger */
    p.phases = SEARCH_PHASE_ALL;
    p.race_z = 3.0;
    p.race_min = 16;
    p.threads = 0;
    p.seed = 0;
    return p;
}

void search_params_default_prior(SearchParams *p, int k, double mass) {
    char e[200];
    const NetModel *m = netmodel_get_current(e, sizeof e);
    if (!m) return;   /* ohne Modell verhält sich die Suche wie bisher */
    p->prior_model = m;
    p->prior_k = k;
    p->prior_mass = mass;
}

void search_params_default_wert(SearchParams *p) {
    char e[300];
    const WertModel *m = wertmodel_get_current(e, sizeof e);
    if (m) p->wert_model = m;
}

bool search_parse_time_ms(const char *text, double *ms) {
    if (!text || !*text) return false;
    char *end;
    double v = strtod(text, &end);
    if (end == text || v < 0) return false;
    if (strcmp(end, "ms") == 0 || *end == 0) *ms = v;
    else if (strcmp(end, "s") == 0) *ms = v * 1000.0;
    else return false;
    return true;
}

static bool parse_bool(const char *v, bool *out) {
    if (!strcmp(v, "an") || !strcmp(v, "ja") || !strcmp(v, "1") || !strcmp(v, "true")) { *out = true; return true; }
    if (!strcmp(v, "aus") || !strcmp(v, "nein") || !strcmp(v, "0") || !strcmp(v, "false")) { *out = false; return true; }
    return false;
}

bool search_params_apply(SearchParams *p, const char *spec, char *err, size_t cap) {
    if (!spec) return true;
    char buf[600];
    if (strlen(spec) >= sizeof buf) {
        snprintf(err, cap, "Parameter zu lang.");
        return false;
    }
    snprintf(buf, sizeof buf, "%s", spec);
    char *save = NULL;
    for (char *tok = strtok_r(buf, ", ", &save); tok; tok = strtok_r(NULL, ", ", &save)) {
        char *eq = strchr(tok, '=');
        if (!eq) {
            snprintf(err, cap, "Parameter „%s“ ohne Wert (erwartet schluessel=wert).", tok);
            return false;
        }
        *eq = 0;
        const char *k = tok, *v = eq + 1;
        char *end;
        for (char *q = tok; *q; q++) *q = (char)tolower((unsigned char)*q);
        {   /* Werte klein schreiben, außer dem Modellpfad (der Pfad behält seine Schreibweise) */
            double num;
            char *e2;
            num = strtod(v, &e2);
            (void)num;
            bool path_value = (!strcmp(k, "prior") && !(e2 != v && *e2 == 0)) || !strcmp(k, "wert");
            if (!path_value) for (char *q = eq + 1; *q; q++) *q = (char)tolower((unsigned char)*q);
        }
        if (!strcmp(k, "samples") || !strcmp(k, "welten")) {
            long n = strtol(v, &end, 10);
            if (*end || n < 1 || n > 1000000) { snprintf(err, cap, "samples: Zahl von 1 bis 1000000 erwartet, nicht „%s“.", v); return false; }
            p->samples = (int)n;
        } else if (!strcmp(k, "zeit")) {
            double ms;
            if (!search_parse_time_ms(v, &ms) || ms < 1) { snprintf(err, cap, "zeit: z. B. 500ms oder 1.5s erwartet, nicht „%s“.", v); return false; }
            p->samples = 0;
            p->time_ms = ms;
        } else if (!strcmp(k, "eile")) {
            long n = strtol(v, &end, 10);
            if (*end || n < 1 || n > 1000000) { snprintf(err, cap, "eile: Zahl von 1 bis 1000000 erwartet, nicht „%s“.", v); return false; }
            p->hurry_samples = (int)n;
        } else if (!strcmp(k, "ziel")) {
            if (!strcmp(v, "eigen")) p->objective = SEARCH_OWN;
            else if (!strcmp(v, "relativ")) p->objective = SEARCH_RELATIVE;
            else { snprintf(err, cap, "ziel: eigen oder relativ erwartet, nicht „%s“.", v); return false; }
        } else if (!strcmp(k, "gewicht")) {
            if (!parse_bool(v, &p->weight_bids)) { snprintf(err, cap, "gewicht: an oder aus erwartet, nicht „%s“.", v); return false; }
        } else if (!strcmp(k, "pool")) {
            long n = strtol(v, &end, 10);
            if (*end || n < 1 || n > 32) { snprintf(err, cap, "pool: Zahl von 1 bis 32 erwartet."); return false; }
            p->weight_pool = (int)n;
        } else if (!strcmp(k, "sigma")) {
            double d = strtod(v, &end);
            if (*end || d < 0.1 || d > 10) { snprintf(err, cap, "sigma: Zahl von 0.1 bis 10 erwartet."); return false; }
            p->weight_sigma = d;
        } else if (!strcmp(k, "eps")) {
            double d = strtod(v, &end);
            if (*end || d < 0 || d > 1) { snprintf(err, cap, "eps: Zahl von 0 bis 1 erwartet."); return false; }
            p->rollout_eps = d;
        } else if (!strcmp(k, "prior")) {
            double d = strtod(v, &end);
            if (end != v && !*end) {   /* Zahl: alter Bonus für die Aktion der Rollout-Politik */
                if (d < 0 || d > 100) { snprintf(err, cap, "prior: Zahl von 0 bis 100 (Bonus in Punkten), Modellpfad, „aktuell“ oder „aus“ erwartet."); return false; }
                p->prior_bonus = d;
            } else if (!strcmp(v, "aus")) {
                p->prior_model = NULL;
            } else {
                const NetModel *m = !strcmp(v, "aktuell") ? netmodel_get_current(err, cap) : netmodel_get(v, err, cap);
                if (!m) return false;
                p->prior_model = m;
            }
        } else if (!strcmp(k, "wert")) {
            if (!strcmp(v, "aus")) p->wert_model = NULL;
            else {
                const WertModel *m = !strcmp(v, "aktuell") ? wertmodel_get_current(err, cap) : wertmodel_get(v, err, cap);
                if (!m) return false;
                p->wert_model = m;
            }
        } else if (!strcmp(k, "wert_k")) {
            if (!strcmp(v, "ende")) p->wert_k = SEARCH_WERT_ENDE;
            else {
                long n = strtol(v, &end, 10);
                if (*end || n < 0 || n > 20) { snprintf(err, cap, "wert_k: Zahl von 0 bis 20 oder „ende“ erwartet, nicht „%s“.", v); return false; }
                p->wert_k = (int)n;
            }
        } else if (!strcmp(k, "wert_phase")) {
            if (!strcmp(v, "alle")) p->wert_phases = SEARCH_PHASE_ALL;
            else if (!strcmp(v, "ansage")) p->wert_phases = SEARCH_PHASE_BID;
            else if (!strcmp(v, "spiel")) p->wert_phases = SEARCH_PHASE_PLAY;
            else { snprintf(err, cap, "wert_phase: alle, ansage oder spiel erwartet, nicht „%s“.", v); return false; }
        } else if (!strcmp(k, "wert_rest")) {
            long n = strtol(v, &end, 10);
            if (*end || n < 1 || n > 20) { snprintf(err, cap, "wert_rest: Zahl von 1 bis 20 erwartet, nicht „%s“.", v); return false; }
            p->wert_rest = (int)n;
        } else if (!strcmp(k, "k")) {
            if (!strcmp(v, "alle")) p->prior_k = SEARCH_PRIOR_ALL;
            else {
                long n = strtol(v, &end, 10);
                if (*end || n < 1 || n > MAX_LEGAL_ACTIONS) { snprintf(err, cap, "k: Zahl von 1 bis %d oder „alle“ erwartet, nicht „%s“.", MAX_LEGAL_ACTIONS, v); return false; }
                p->prior_k = (int)n;
            }
        } else if (!strcmp(k, "masse")) {
            double d = strtod(v, &end);
            if (*end || d < 0 || d > 1) { snprintf(err, cap, "masse: Zahl von 0 bis 1 erwartet."); return false; }
            p->prior_mass = d;
        } else if (!strcmp(k, "gebote")) {
            if (!strcmp(v, "real")) p->realistic_bids = true;
            else if (!strcmp(v, "orakel")) p->realistic_bids = false;
            else { snprintf(err, cap, "gebote: real oder orakel erwartet, nicht „%s“.", v); return false; }
        } else if (!strcmp(k, "phase")) {
            if (!strcmp(v, "alle")) p->phases = SEARCH_PHASE_ALL;
            else if (!strcmp(v, "ansage")) p->phases = SEARCH_PHASE_BID;
            else if (!strcmp(v, "spiel")) p->phases = SEARCH_PHASE_PLAY;
            else { snprintf(err, cap, "phase: alle, ansage oder spiel erwartet, nicht „%s“.", v); return false; }
        } else if (!strcmp(k, "race")) {
            double d = strtod(v, &end);
            if (*end || d < 0 || d > 20) { snprintf(err, cap, "race: Zahl von 0 (aus) bis 20 erwartet."); return false; }
            p->race_z = d;
        } else if (!strcmp(k, "threads")) {
            long n = strtol(v, &end, 10);
            if (*end || n < 0 || n > 256) { snprintf(err, cap, "threads: Zahl von 0 bis 256 erwartet."); return false; }
            p->threads = (int)n;
        } else if (!strcmp(k, "seed")) {
            unsigned long long n = strtoull(v, &end, 10);
            if (*end) { snprintf(err, cap, "seed: Zahl erwartet."); return false; }
            p->seed = n;
        } else {
            snprintf(err, cap, "Unbekannter Parameter „%s“ (möglich: samples, zeit, eile, ziel, gewicht, pool, sigma, eps, prior, race, phase, gebote, threads, seed, k, masse, wert, wert_k, wert_rest, wert_phase).", k);
            return false;
        }
    }
    return true;
}

size_t search_describe(const SearchParams *p, char *buf, size_t cap) {
    char b[100];
    if (p->samples > 0) snprintf(b, sizeof b, "PIMC %d Welten", p->samples);
    else if (p->time_ms >= 1000 && fmod(p->time_ms, 100) == 0) snprintf(b, sizeof b, "PIMC %.1f s", p->time_ms / 1000.0);
    else snprintf(b, sizeof b, "PIMC %.0f ms", p->time_ms);
    char pr[200] = "";
    if (p->prior_model) {
        if (p->prior_k >= SEARCH_PRIOR_ALL) snprintf(pr, sizeof pr, ", Prior: alle Kandidaten");
        else snprintf(pr, sizeof pr, ", Prior: Top-%d / %.0f %%", p->prior_k, p->prior_mass * 100.0);
    }
    if (p->wert_model && p->wert_k < SEARCH_WERT_ENDE) {
        size_t l = strlen(pr);
        snprintf(pr + l, sizeof pr - l, ", Wert %s k=%d%s", p->wert_model->name, p->wert_k,
                 p->wert_phases == SEARCH_PHASE_PLAY ? " nur Spiel" : p->wert_phases == SEARCH_PHASE_BID ? " nur Ansage" : "");
    }
    int n = snprintf(buf, cap, "%s%s%s%s%s", b, pr, p->objective == SEARCH_RELATIVE ? ", relativ" : "",
                     p->weight_bids ? ", Ansage-Gewichtung" : "",
                     p->phases == SEARCH_PHASE_BID ? ", nur Ansage" : p->phases == SEARCH_PHASE_PLAY ? ", nur Spiel" : "");
    return n < 0 ? 0 : (size_t)n;
}

/* Eigene Ansage in der Trumpfwahl (Dealer, Werwolf-Besitzer): Die Heuristik bietet für eine starke Farbhand zu niedrig (ihre Ansage
 * ist auf ihr eigenes Spiel abgestimmt, nicht auf das Maximum), sodass die Trumpfwahl die Farbe mit den meisten eigenen Stichen
 * abwertet (Rollout: Ansage 1, dann 2–3 Stiche). Deshalb bekommt jede Trumpfaktion eine feste eigene Ansage = die im Mittel über
 * einige Welten erreichbare Stichzahl (alles auf Stiche gespielt, höchste erlaubte Ansage), gerundet; im Rollout bietet der
 * Betrachter die nächste erlaubte Ansage. Die Ansage hängt damit nicht von der einzelnen Welt ab (keine Vorkenntnis der Gegner). */
static inline bool at_trick_start(const RoundState *s) { return s->phase == PHASE_PLAY && s->trick_len == 0; }

/* stop < 0: bis zum Rundenende; sonst bis zum (stop+1)-ten Stichbeginn (der aktuelle Zustand zählt mit). */
static void rollout_stop(RoundState *s, Rng *rng, double eps, bool realistic_bids, int me, int fixed_bid, int stop) {
    Action legal[MAX_LEGAL_ACTIONS];
    int starts = 0;
    while (!round_is_over(s)) {
        if (stop >= 0 && at_trick_start(s) && starts++ >= stop) return;
        Action a;
        if (fixed_bid >= 0 && s->phase == PHASE_BIDDING && s->current == me) {
            int nl = round_legal_actions(s, legal), best = 0, bd = 1 << 20;
            for (int i = 0; i < nl; i++) {
                int d = abs(legal[i].arg - fixed_bid);
                if (d < bd) { bd = d; best = i; }
            }
            a = legal[best];
        } else if (eps > 0 && rng_double(rng) < eps) {
            int n = round_legal_actions(s, legal);
            a = legal[n <= 1 ? 0 : (int)rng_below(rng, (uint64_t)n)];
        } else {
            a = heuristic_choose_truth_ex(NULL, s, realistic_bids);
        }
        round_apply(s, a);
    }
}

static void rollout(RoundState *s, Rng *rng, double eps, bool realistic_bids, int me, int fixed_bid) {
    rollout_stop(s, rng, eps, realistic_bids, me, fixed_bid, -1);
}

/* Stichzahl des Betrachters, wenn er nach der Trumpfaktion mit der höchsten erlaubten Ansage alles auf Stiche spielt. */
static int potential_tricks(const RoundState *after_trump, int me, bool realistic_bids) {
    Action legal[MAX_LEGAL_ACTIONS];
    RoundState r = *after_trump;
    while (!round_is_over(&r)) {
        Action a;
        if (r.phase == PHASE_BIDDING && r.current == me) {
            int nl = round_legal_actions(&r, legal);
            a = legal[nl - 1];
        } else {
            a = heuristic_choose_truth_ex(NULL, &r, realistic_bids);
        }
        round_apply(&r, a);
    }
    return r.tricks_won[me];
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* Tatsächliches Exemplar auf der Hand für den Vertreter einer Weitergabe-Aktion (Zauberer 52, Narr 56). */
static Card resolve_exemplar(CardSet hand, Card c) {
    if (card_is_wizard(c)) {
        for (Card w = CARD_WIZARD_FIRST; w < CARD_WIZARD_FIRST + NUM_WIZARDS; w++)
            if (cs_contains(hand, w)) return w;
    } else if (card_is_jester(c)) {
        for (Card j = CARD_JESTER_FIRST; j < CARD_JESTER_FIRST + NUM_JESTERS; j++)
            if (cs_contains(hand, j)) return j;
    }
    return c;
}

/* Jongleur-Weitergabe: Alle Gegner wählen ihre Karte (Rollout-Politik, ohne die Wahl der anderen zu kennen); danach fehlt
 * nur noch meine Wahl, die den Tausch ausführt. */
static void prepare_pass_world(RoundState *w, int me) {
    int n = w->cfg.players;
    RoundState tmp;
    for (int p = 0; p < n; p++) {
        if (p == me) continue;
        tmp = *w;
        tmp.current = (uint8_t)p;
        Action a = heuristic_choose_truth(NULL, &tmp);
        w->pass_pick[p] = resolve_exemplar(w->hands[p], a.card);
    }
    w->pass_count = (uint8_t)(n - 1);
    w->current = (uint8_t)me;
}

enum { BATCH_MAX = 64 };

typedef struct {
    const SearchParams *P;
    const InfoState *is;
    int n, me;
    Action legal[MAX_LEGAL_ACTIONS];
    bool active[MAX_LEGAL_ACTIONS];   /* nur diese Aktionen werden noch bewertet (Racing) */
    uint64_t seed;
    bool pass;
    bool probe_bid;   /* Trumpfwahl: feste eigene Ansage je Trumpfaktion (fixed_bid) */
    bool want_tricks; /* Ansage: Stichzahl-Verteilung gebraucht */
    bool use_wert;    /* Wertnetz in dieser Entscheidung */
    WertWork **wwork; /* Wertnetz: Arbeitsbereich je Thread (Index omp_get_thread_num) */
    int fixed_bid[MAX_LEGAL_ACTIONS];
} Ctx;

typedef struct {
    bool ok;
    double val[MAX_LEGAL_ACTIONS];
    uint8_t tricks[MAX_LEGAL_ACTIONS];
    bool soft[MAX_LEGAL_ACTIONS];                         /* Stichzahl als Verteilung (Wertnetz) statt `tricks` */
    float tdist[MAX_LEGAL_ACTIONS][MAX_ROUND_CARDS + 1];
    SamplerStats st;
} WorldEval;

static double objective_value(const SearchParams *P, const RoundState *s, int me) {
    int sc[MAX_PLAYERS];
    round_scores(s, sc);
    if (P->objective == SEARCH_RELATIVE) {
        int n = s->cfg.players;
        double others = 0;
        for (int p = 0; p < n; p++)
            if (p != me) others += sc[p];
        return sc[me] - others / (n - 1);
    }
    return sc[me];
}

static void eval_world(const Ctx *C, int idx, WorldEval *out) {
    const SearchParams *P = C->P;
    uint64_t x = C->seed + 0x9E3779B97F4A7C15ULL * (uint64_t)(idx + 1);
    Rng wr;
    rng_seed(&wr, splitmix64_next(&x));
    memset(&out->st, 0, sizeof out->st);
    for (int a = 0; a < C->n; a++) out->val[a] = NAN;   /* NAN = in dieser Welt nicht bewertet (Racing, Prior) */
    RoundState w;
    bool ok = P->weight_bids ? sampler_draw_weighted(C->is, &wr, P->weight_pool, P->weight_sigma, &w, &out->st)
                             : sampler_draw(C->is, &wr, &w, &out->st);
    out->ok = ok;
    if (!ok) return;
    uint64_t roll_seed = rng_next(&wr);
    if (C->pass) prepare_pass_world(&w, C->me);
    bool use_wert = C->use_wert;
    RoundState pend[MAX_LEGAL_ACTIONS];
    int pact[MAX_LEGAL_ACTIONS], np = 0;
    for (int a = 0; a < C->n; a++) {
        out->soft[a] = false;
        if (!C->active[a]) continue;
        RoundState r = w;
        Rng rr;
        rng_seed(&rr, roll_seed);   /* gleiche Rollout-Zufallszahlen für jede Aktion (Common Random Numbers) */
        round_apply(&r, C->legal[a]);
        int fb = C->probe_bid ? C->fixed_bid[a] : -1;
        if (use_wert) {
            rollout_stop(&r, &rr, P->rollout_eps, P->realistic_bids, C->me, fb, P->wert_k);
            if (!round_is_over(&r) && (int)r.round - (int)r.tricks_played >= P->wert_rest) {
                pend[np] = r;
                pact[np++] = a;
                continue;
            }
        }
        rollout(&r, &rr, P->rollout_eps, P->realistic_bids, C->me, fb);
        out->val[a] = objective_value(P, &r, C->me);
        out->tricks[a] = r.tricks_won[C->me];
    }
    if (np == 0) return;
    /* Wertnetz: alle offenen Zustände dieser Welt in einem Bündel (bei ziel=relativ zusätzlich aus Sicht jedes Gegners) */
    int n = w.cfg.players, per = P->objective == SEARCH_RELATIVE ? n : 1;
    const RoundState *rows[MAX_LEGAL_ACTIONS * MAX_PLAYERS];
    uint8_t persp[MAX_LEGAL_ACTIONS * MAX_PLAYERS];
    float pts[MAX_LEGAL_ACTIONS * MAX_PLAYERS];
    float tri[MAX_LEGAL_ACTIONS * MAX_PLAYERS * NET_AUX];
    WertWork *ww = C->wwork[omp_get_thread_num()];
    int nr = 0;
    for (int i = 0; i < np; i++) {
        rows[nr] = &pend[i];
        persp[nr++] = (uint8_t)C->me;
        for (int q = 0; per > 1 && q < n; q++)
            if (q != C->me) { rows[nr] = &pend[i]; persp[nr++] = (uint8_t)q; }
    }
    if (!wertmodel_eval(ww, rows, persp, nr, pts, C->want_tricks ? tri : NULL)) {
        for (int i = 0; i < np; i++) { /* Speichermangel: normal zu Ende spielen */
            RoundState r = pend[i];
            Rng rr;
            rng_seed(&rr, roll_seed);
            rollout(&r, &rr, P->rollout_eps, P->realistic_bids, C->me, C->probe_bid ? C->fixed_bid[pact[i]] : -1);
            out->val[pact[i]] = objective_value(P, &r, C->me);
            out->tricks[pact[i]] = r.tricks_won[C->me];
        }
        return;
    }
    for (int i = 0; i < np; i++) {
        int a = pact[i];
        const float *pi = pts + (size_t)i * per;
        double v = pi[0];
        if (per > 1) {
            double others = 0;
            for (int q = 1; q < per; q++) others += pi[q];
            v -= others / (n - 1);
        }
        out->val[a] = v;
        out->tricks[a] = 0;
        if (C->want_tricks) {
            out->soft[a] = true;
            const float *t = tri + (size_t)i * per * NET_AUX;
            /* nur erreichbare Stichzahlen: schon gewonnene bis gewonnene + übrige Stiche */
            int lo = pend[i].tricks_won[C->me], hi = lo + (int)pend[i].round - (int)pend[i].tricks_played;
            double z = 0;
            for (int k = lo; k <= hi && k <= MAX_ROUND_CARDS; k++) z += t[k];
            for (int k = 0; k <= MAX_ROUND_CARDS; k++)
                out->tdist[a][k] = (k >= lo && k <= hi) ? (z > 0 ? (float)(t[k] / z) : (float)(1.0 / (hi - lo + 1))) : 0.0f;
        }
    }
}

static void finish_rank(SearchResult *res, const double *score) {
    for (int i = 0; i < res->n; i++) res->rank[i] = i;
    for (int i = 1; i < res->n; i++) { /* stabile Einfügesortierung: absteigend, Gleichstand = niedrigerer Index zuerst */
        int k = res->rank[i], j = i - 1;
        while (j >= 0 && score[res->rank[j]] < score[k]) { res->rank[j + 1] = res->rank[j]; j--; }
        res->rank[j + 1] = k;
    }
    res->best = res->rank[0];
}

/* Zustand einer laufenden Suche (search_begin … search_end). Alles, was zwischen zwei Bündeln von Welten weiterlebt, steht hier;
 * search_decide ist search_begin, ein search_step ohne Zeitgrenze und search_end. */
struct SearchJob {
    SearchParams P;   /* Kopie: der Aufrufer darf seine Parameter während der Suche ändern oder freigeben */
    InfoState v;
    Ctx C;
    SearchResult res;
    bool done;        /* nichts mehr zu rechnen (search_step liefert true) */
    bool failed;      /* Speichermangel: search_end liefert false */
    bool hurry;       /* search_hurry: beim nächsten Bündelende aufhören, sobald hurry_min Welten gerechnet sind */
    bool timed;
    int threads, target, batch, nactive, done_worlds, valid;
    double t0;
    Action prior;
    WertWork *works[256];
    double sum[MAX_LEGAL_ACTIONS], sumsq[MAX_LEGAL_ACTIONS];
    int cnt[MAX_LEGAL_ACTIONS];
    double tcount[MAX_LEGAL_ACTIONS][MAX_ROUND_CARDS + 1];
    WorldEval *ev;
    size_t vcap;
    double *V;   /* Werte je Welt und Aktion (für den gepaarten Vergleich beim Racing) */
};

static void job_release(SearchJob *j) {
    free(j->ev);
    j->ev = NULL;
    for (int t = 0; t < j->threads; t++) {
        wertmodel_work_free(j->works[t]);
        j->works[t] = NULL;
    }
}

SearchJob *search_begin(const SearchParams *P_in, const InfoState *is_in) {
    SearchJob *j = calloc(1, sizeof *j);
    if (!j) return NULL;
    j->P = *P_in;
    const SearchParams *P = &j->P;
    SearchResult *res = &j->res;
    InfoState *v = &j->v;
    Ctx *C = &j->C;
    *v = *is_in;
    if (v->phase == PHASE_JUGGLER_PASS) v->current = v->me;   /* die Reihenfolge der Weitergaben ist dem Betrachter unbekannt */
    C->P = P;
    C->is = v;
    C->me = v->me;
    C->n = infostate_legal_own_actions(v, C->legal);
    C->pass = v->phase == PHASE_JUGGLER_PASS;
    C->probe_bid = v->phase == PHASE_TRUMP_CHOICE || v->phase == PHASE_WEREWOLF_CHOICE;
    C->want_tricks = v->phase == PHASE_BIDDING;
    if (C->n <= 0) { free(j); return NULL; }
    res->n = C->n;
    res->has_tricks = v->phase == PHASE_BIDDING;
    for (int a = 0; a < C->n; a++) res->act[a].action = C->legal[a];
    j->t0 = now_ms();
    if (C->n == 1) {
        res->trivial = true;
        res->best = 0;
        res->rank[0] = 0;
        res->seconds = (now_ms() - j->t0) / 1000.0;
        j->done = true;
        return j;
    }
    uint64_t seed = P->seed ? P->seed : 0x5EA4C8D1ULL;
    C->seed = seed;
    for (int a = 0; a < C->n; a++) {
        C->fixed_bid[a] = -1;
    }
    if (C->probe_bid) { /* Trumpfwahl: feste eigene Ansage je Trumpfaktion aus der mittleren erreichbaren Stichzahl */
        int K = P->samples > 0 && P->samples < 64 ? P->samples : 64;
        double sum[MAX_LEGAL_ACTIONS] = {0};
        int ok = 0;
        for (int i = 0; i < K; i++) {
            uint64_t x = (seed ^ 0xB1D5B1D5ULL) + 0x9E3779B97F4A7C15ULL * (uint64_t)(i + 1);
            Rng wr;
            rng_seed(&wr, splitmix64_next(&x));
            RoundState w;
            if (!sampler_draw(v, &wr, &w, NULL)) continue;
            for (int a = 0; a < C->n; a++) {
                RoundState r = w;
                round_apply(&r, C->legal[a]);
                sum[a] += potential_tricks(&r, C->me, P->realistic_bids);
            }
            ok++;
        }
        if (ok > 0)
            for (int a = 0; a < C->n; a++) C->fixed_bid[a] = (int)(sum[a] / ok + 0.5);
    }
    int threads = P->threads;
#ifdef _OPENMP
    if (threads <= 0) threads = omp_get_max_threads();
#else
    threads = 1;
#endif
    if (threads < 1) threads = 1;
    if (threads > 256) threads = 256;
    j->threads = threads;
    j->timed = P->samples <= 0;
    j->target = j->timed ? (P->max_samples > 0 ? P->max_samples : 100000) : P->samples;
    int batch = j->timed ? threads * 4 : BATCH_MAX;
    if (batch < 8) batch = 8;
    if (batch > BATCH_MAX) batch = BATCH_MAX;
    j->batch = batch;

    {
        bool bidlike = v->phase == PHASE_BIDDING || v->phase == PHASE_TRUMP_CHOICE || v->phase == PHASE_WEREWOLF_CHOICE;
        C->use_wert = P->wert_model && P->wert_k < SEARCH_WERT_ENDE && (P->wert_phases & (bidlike ? SEARCH_PHASE_BID : SEARCH_PHASE_PLAY));
    }
    if (C->use_wert)
        for (int t = 0; t < threads; t++) j->works[t] = wertmodel_work_new(P->wert_model);   /* NULL: eval_world spielt dann normal zu Ende */
    C->wwork = j->works;
    if (C->use_wert && !j->works[0]) C->use_wert = false;   /* Speichermangel: ohne Wertnetz */
    if (C->use_wert) res->wert_used = P->wert_model;
    j->ev = malloc(sizeof *j->ev * BATCH_MAX);
    if (!j->ev) { job_release(j); j->failed = j->done = true; return j; }
    for (int a = 0; a < C->n; a++) C->active[a] = true;
    j->nactive = C->n;
    if (P->prior_model) { /* Policy-Prior: ein Netz-Aufruf auf dem InfoState (Zeit zählt zum Budget) */
        double tp0 = now_ms();
        float pp[MAX_LEGAL_ACTIONS];
        if (netmodel_policy(P->prior_model, v, C->legal, C->n, pp, NULL)) {
            double z = 0;
            bool good = true;
            for (int a = 0; a < C->n; a++) {
                if (!(pp[a] >= 0.0f) || !isfinite(pp[a])) good = false;
                z += pp[a];
            }
            if (good && z > 0) {
                res->has_prior = true;
                res->prior_used = P->prior_model;
                for (int a = 0; a < C->n; a++) res->prior_p[a] = (float)(pp[a] / z);
                int order[MAX_LEGAL_ACTIONS];
                for (int a = 0; a < C->n; a++) order[a] = a;
                for (int i = 1; i < C->n; i++) { /* absteigend nach Prior, Gleichstand: niedrigerer Index zuerst */
                    int k = order[i], q = i - 1;
                    while (q >= 0 && res->prior_p[order[q]] < res->prior_p[k]) { order[q + 1] = order[q]; q--; }
                    order[q + 1] = k;
                }
                int keep = P->prior_k < 1 ? 1 : P->prior_k;
                double cum = 0;
                int m = 0;
                while (m < C->n && cum < P->prior_mass - 1e-9) cum += res->prior_p[order[m++]];
                if (m > keep) keep = m;
                if (keep < 1) keep = 1;
                if (keep < C->n) {
                    for (int i = keep; i < C->n; i++) C->active[order[i]] = false;
                    j->nactive = keep;
                    res->excluded = C->n - keep;
                }
            }
        }
        res->prior_seconds = (now_ms() - tp0) / 1000.0;
    }
    j->prior = (Action){ACT_NONE, CARD_NONE, 0};
    if (P->prior_bonus > 0) j->prior = heuristic_choose(NULL, v);
    return j;
}

/* Ein Bündel von Welten rechnen und einrechnen; danach Racing. false bei Speichermangel. */
static bool job_batch(SearchJob *j) {
    const SearchParams *P = &j->P;
    Ctx *C = &j->C;
    SearchResult *res = &j->res;
    static const int TCAP = MAX_ROUND_CARDS + 1;
    int count = j->target - j->done_worlds < j->batch ? j->target - j->done_worlds : j->batch;
    int done = j->done_worlds, threads = j->threads;
    WorldEval *ev = j->ev;
    (void)threads;
#ifdef _OPENMP
#pragma omp parallel for num_threads(threads) schedule(dynamic, 1)
#endif
    for (int i = 0; i < count; i++) eval_world(C, done + i, &ev[i]);
    if ((P->race_z > 0 || P->paired) && (size_t)(j->valid + count) * MAX_LEGAL_ACTIONS > j->vcap) {
        j->vcap = (size_t)(j->valid + count + 256) * MAX_LEGAL_ACTIONS * 2 / MAX_LEGAL_ACTIONS * MAX_LEGAL_ACTIONS;
        double *nv = realloc(j->V, j->vcap * sizeof *j->V);
        if (!nv) return false;
        j->V = nv;
    }
    double *V = j->V;
    for (int i = 0; i < count; i++) { /* feste Reihenfolge: threadunabhängig */
        sampler_stats_add(&res->sampler, &ev[i].st);
        if (!ev[i].ok) continue;
        if (V)
            for (int a = 0; a < C->n; a++) V[(size_t)j->valid * MAX_LEGAL_ACTIONS + a] = NAN;
        for (int a = 0; a < C->n; a++) {
            double x = ev[i].val[a];
            if (!C->active[a] || isnan(x)) continue;
            j->sum[a] += x;
            j->sumsq[a] += x * x;
            j->cnt[a]++;
            if (ev[i].soft[a]) {
                for (int t = 0; t < TCAP; t++) j->tcount[a][t] += ev[i].tdist[a][t];
            } else {
                int t = ev[i].tricks[a];
                if (t < TCAP) j->tcount[a][t] += 1.0;
            }
            if (V) V[(size_t)j->valid * MAX_LEGAL_ACTIONS + a] = x;
        }
        j->valid++;
        res->worlds++;
    }
    j->done_worlds += count;
    /* Racing: Aktionen, die gepaart gegen die derzeit beste Aktion deutlich zurückliegen, scheiden aus. */
    if (P->race_z > 0 && j->nactive > 1 && j->valid >= P->race_min) {
        int lead = -1;
        const double *sum = j->sum;
        const int *cnt = j->cnt;
        for (int a = 0; a < C->n; a++) /* nach Mittelwert (mit Prior-Welten haben die Aktionen verschieden viele Welten) */
            if (C->active[a] && cnt[a] > 0 && (lead < 0 || sum[a] / cnt[a] > sum[lead] / cnt[lead])) lead = a;
        for (int a = 0; a < C->n && lead >= 0; a++) {
            if (!C->active[a] || a == lead || j->nactive <= 1) continue;
            if (P->prior_bonus > 0 && action_equal(C->legal[a], j->prior)) continue;
            double sd = 0, sd2 = 0;
            int m = 0;   /* gepaart nur über die Welten, in denen beide bewertet wurden */
            for (int i = 0; i < j->valid; i++) {
                double x1 = V[(size_t)i * MAX_LEGAL_ACTIONS + lead], x2 = V[(size_t)i * MAX_LEGAL_ACTIONS + a];
                if (isnan(x1) || isnan(x2)) continue;
                double d = x1 - x2;
                sd += d;
                sd2 += d * d;
                m++;
            }
            if (m < P->race_min) continue;
            double md = sd / m, var = m > 1 ? (sd2 - sd * sd / m) / (m - 1) : 0;
            double se = sqrt(var > 0 ? var / m : 0);
            if (md > 0 && md > P->race_z * se) { C->active[a] = false; j->nactive--; }
        }
    }
    return true;
}

int search_hurry_min(const SearchParams *p) {
    return p->hurry_samples > p->min_samples ? p->hurry_samples : p->min_samples;
}

bool search_step(SearchJob *j, double slice_ms) {
    if (j->done) return true;
    const SearchParams *P = &j->P;
    double s0 = now_ms();
    for (;;) {
        if (j->done_worlds >= j->target) break;
        if (j->timed && j->done_worlds >= P->min_samples && now_ms() - j->t0 >= P->time_ms) break;
        /* Beeilen nur mit Zeitbudget: Mit fester Weltzahl bleibt die Entscheidung reproduzierbar. */
        if (j->timed && j->hurry && j->done_worlds >= search_hurry_min(P)) break;
        if (!job_batch(j)) {
            job_release(j);
            j->failed = j->done = true;
            return true;
        }
        /* Scheibe zu Ende: erst nach einem vollen Bündel, damit Bündel und Racing dieselben sind wie ohne Scheiben. */
        if (slice_ms > 0 && now_ms() - s0 >= slice_ms && j->done_worlds < j->target) return false;
    }
    j->done = true;
    return true;
}

void search_hurry(SearchJob *j) { j->hurry = true; }

int search_job_worlds(const SearchJob *j) { return j->done_worlds; }

bool search_end(SearchJob *j, SearchResult *out) {
    if (!j) return false;
    if (!j->done) search_step(j, 0);
    bool ok = !j->failed;
    job_release(j);
    SearchResult *res = &j->res;
    const SearchParams *P = &j->P;
    Ctx *C = &j->C;
    if (ok && !res->trivial) {
        static const int TCAP = MAX_ROUND_CARDS + 1;
        double score[MAX_LEGAL_ACTIONS];
        for (int a = 0; a < C->n; a++) {
            SearchActionStat *st = &res->act[a];
            int cnt = j->cnt[a];
            double sum = j->sum[a];
            st->worlds = cnt;
            if (cnt > 0) {
                st->mean = sum / cnt;
                double var = cnt > 1 ? (j->sumsq[a] - sum * sum / cnt) / (cnt - 1) : 0;
                st->se = var > 0 ? sqrt(var / cnt) : 0;
                if (res->has_tricks)
                    for (int t = 0; t < TCAP; t++) st->tricks[t] = (float)(j->tcount[a][t] / (double)cnt);
            }
            /* Ausgeschiedene Aktionen (Racing) stehen hinter allen im Rennen gebliebenen. */
            score[a] = st->mean + (action_equal(C->legal[a], j->prior) ? P->prior_bonus : 0.0) - (C->active[a] ? 0.0 : 1e6);
        }
        if (res->worlds == 0) { /* keine Welt ziehbar (widersprüchlicher InfoState): Heuristik */
            Action h = heuristic_choose(NULL, &j->v);
            for (int a = 0; a < C->n; a++) score[a] = action_equal(C->legal[a], h) ? 1 : 0;
        }
        finish_rank(res, score);
        double *V = j->V;
        if (V && P->paired && res->worlds > 0) {
            int b = res->best;
            for (int a = 0; a < C->n; a++) {
                if (a == b) continue;
                double sd = 0, sd2 = 0;
                int m = 0;
                for (int i = 0; i < j->valid; i++) {
                    double x1 = V[(size_t)i * MAX_LEGAL_ACTIONS + b], x2 = V[(size_t)i * MAX_LEGAL_ACTIONS + a];
                    if (isnan(x1) || isnan(x2)) continue;
                    double d = x1 - x2;
                    sd += d;
                    sd2 += d * d;
                    m++;
                }
                if (m < 2) continue;
                double var = (sd2 - sd * sd / m) / (m - 1);
                res->act[a].gap = sd / m;
                res->act[a].gap_se = var > 0 ? sqrt(var / m) : 0;
            }
        }
        res->seconds = (now_ms() - j->t0) / 1000.0;
    }
    if (ok && out) *out = *res;
    free(j->V);
    free(j);
    return ok;
}

void search_cancel(SearchJob *j) {
    if (!j) return;
    job_release(j);
    free(j->V);
    free(j);
}

bool search_decide(const SearchParams *P, const InfoState *is, SearchResult *res) {
    memset(res, 0, sizeof *res);
    SearchJob *j = search_begin(P, is);
    if (!j) return false;
    search_step(j, 0);
    return search_end(j, res);
}


int search_find(const SearchResult *res, Action a) {
    Action c = action_canonical(a);
    for (int i = 0; i < res->n; i++)
        if (action_equal(res->act[i].action, c)) return i;
    return -1;
}
