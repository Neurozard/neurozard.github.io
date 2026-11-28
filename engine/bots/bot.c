#define _POSIX_C_SOURCE 200809L
#include "bots/bot.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bots/heuristic.h"
#include "bots/ismcts.h"
#include "bots/search.h"

/* Standard-Prior von `such` gegen Menschen: k = 4 Kandidaten, mindestens 90 % Prior-Masse. */
#define SOLO_PRIOR_K 4
#define SOLO_PRIOR_MASS 0.9

static const HeuParams *heu_params(void) { return heuristic_params_ref(); }

static Action choose_random(Bot *self, const InfoState *is, Rng *rng) {
    (void)self;
    Action legal[MAX_LEGAL_ACTIONS];
    int n = infostate_legal_own_actions(is, legal);
    return legal[n <= 1 ? 0 : (int)rng_below(rng, (uint64_t)n)];
}

static Action choose_heuristic(Bot *self, const InfoState *is, Rng *rng) {
    (void)rng;
    return heuristic_choose((const HeuParams *)self->ctx, is);
}

static Action choose_oracle(const Bot *self, const RoundState *truth, const InfoState *is, Rng *rng) {
    (void)rng;
    return heuristic_choose_oracle((const HeuParams *)self->ctx, truth, is);
}

/* Parameter der Suche für diese Entscheidung; false: diese Entscheidung trifft die Heuristik. */
static bool search_prepare(const Bot *self, const InfoState *is, Rng *rng, SearchParams *p) {
    *p = self->sp;
    int need = is->phase == PHASE_BIDDING ? SEARCH_PHASE_BID : SEARCH_PHASE_PLAY;
    if (!(p->phases & need)) return false;
    if (!p->seed) p->seed = rng_next(rng) | 1;   /* je Entscheidung ein Seed aus dem festen Zufall des Platzes */
    return true;
}

static Action search_fallback(const InfoState *is) {
    Action legal[MAX_LEGAL_ACTIONS];
    infostate_legal_own_actions(is, legal);
    return legal[0];
}

static Action choose_search(Bot *self, const InfoState *is, Rng *rng) {
    SearchParams p;
    if (!search_prepare(self, is, rng, &p)) return heuristic_choose((const HeuParams *)NULL, is);
    SearchResult res;
    if (search_decide(&p, is, &res)) return res.act[res.best].action;
    return search_fallback(is);
}

SearchJob *seatbot_begin(SeatBot *b, const RoundState *truth, const InfoState *is, Rng *rng, Action *now) {
    SearchParams p;
    if (b->oracle || b->bot.choose != choose_search) {
        *now = seatbot_choose(b, truth, is, rng);
        return NULL;
    }
    if (!search_prepare(&b->bot, is, rng, &p)) {
        *now = heuristic_choose((const HeuParams *)NULL, is);
        return NULL;
    }
    SearchJob *j = search_begin(&p, is);
    if (!j) *now = search_fallback(is);
    return j;
}

Action seatbot_end(SearchJob *j, const InfoState *is) {
    SearchResult res;
    if (search_end(j, &res)) return res.act[res.best].action;
    return search_fallback(is);
}

static Action choose_ismcts(Bot *self, const InfoState *is, Rng *rng) {
    SearchParams p = self->sp;
    if (!p.seed) p.seed = rng_next(rng) | 1;
    SearchResult res;
    if (ismcts_decide(&p, is, &res)) return res.act[res.best].action;
    Action legal[MAX_LEGAL_ACTIONS];
    infostate_legal_own_actions(is, legal);
    return legal[0];
}

static Action choose_net(Bot *self, const InfoState *is, Rng *rng) {
    Action legal[MAX_LEGAL_ACTIONS];
    int n = infostate_legal_own_actions(is, legal);
    if (n <= 1) return legal[0];
    float p[MAX_LEGAL_ACTIONS];
    if (!netmodel_policy(self->model, is, legal, n, p, NULL)) {
        return heuristic_choose((const HeuParams *)NULL, is);   /* kann nur bei Speichermangel passieren */
    }
    int best = 0;
    for (int i = 1; i < n; i++)
        if (p[i] > p[best]) best = i;
    if (self->temp <= 0) return legal[best];
    /* Ziehen aus p^(1/temp): Gewichte relativ zum größten (stabil auch für kleine temp) */
    double w[MAX_LEGAL_ACTIONS], z = 0, inv = 1.0 / self->temp;
    for (int i = 0; i < n; i++) {
        w[i] = p[i] > 0 ? pow((double)p[i] / (double)p[best], inv) : 0.0;
        z += w[i];
    }
    double u = rng_double(rng) * z;
    for (int i = 0; i < n; i++) {
        u -= w[i];
        if (u < 0) return legal[i];
    }
    return legal[best];
}

static Action choose_unusable(Bot *self, const InfoState *is, Rng *rng) {
    (void)self; (void)is; (void)rng;
    Action none = {ACT_NONE, CARD_NONE, 0};
    return none; /* Das Orakel darf nur über seatbot_choose mit dem Wahrheitszustand gefragt werden. */
}

const char *bot_names_text(void) { return "zufall, heuristik, such, ismcts, netz, orakel (nur Bot-Vergleich)"; }

const char *bot_detail(const Bot *b) { return b->detail_buf[0] ? b->detail_buf : (b->detail ? b->detail : ""); }

void bot_label(const Bot *b, char *buf, size_t cap) {
    if (strcmp(b->name, "netz") == 0 && b->model) {
        snprintf(buf, cap, "Netz G%u%s", b->model->generation, b->temp > 0 ? " T" : "");
        return;
    }
    if (strcmp(b->name, "such") != 0 && strcmp(b->name, "ismcts") != 0) {
        snprintf(buf, cap, "%s", bot_display_name(b->name));
        return;
    }
    const SearchParams *p = &b->sp;
    char budget[24];
    if (p->samples > 0) snprintf(budget, sizeof budget, "%d", p->samples);
    else if (p->time_ms >= 1000) snprintf(budget, sizeof budget, "%.1fs", p->time_ms / 1000.0);
    else snprintf(budget, sizeof budget, "%.0fms", p->time_ms);
    snprintf(buf, cap, "%s %s%s%s%s%s%s%s", bot_display_name(b->name), budget, !(p->wert_model && p->wert_k < SEARCH_WERT_ENDE) ? "" : p->wert_phases == SEARCH_PHASE_PLAY ? " +Wert(S)" : p->wert_phases == SEARCH_PHASE_BID ? " +Wert(A)" : " +Wert",
             p->prior_model ? " +Prior" : "", p->objective == SEARCH_RELATIVE ? " rel" : "",
             p->weight_bids ? " Gew" : "", p->phases == SEARCH_PHASE_BID ? " Ansage" : p->phases == SEARCH_PHASE_PLAY ? " Spiel" : "",
             p->realistic_bids ? "" : " alt");
}

bool bot_list_next(const char **pp, char *item, size_t cap) {
    const char *p = *pp;
    size_t len = 0;
    bool first = true;
    while (*p) {
        const char *end = strchr(p, ',');
        size_t tl = end ? (size_t)(end - p) : strlen(p);
        if (tl == 0) {
            if (first) return false;
            break;
        }
        bool cont = !first && memchr(p, '=', tl) && !memchr(p, ':', tl);
        if (!first && !cont) break;
        if (len + tl + 2 >= cap) return false;
        if (!first) item[len++] = ',';
        memcpy(item + len, p, tl);
        len += tl;
        first = false;
        p = end ? end + 1 : p + tl;
        if (end && !*p) return false;   /* Komma am Ende */
    }
    if (len == 0) return false;
    item[len] = 0;
    *pp = p;
    return true;
}

const char *bot_display_name(const char *name) {
    if (!name) return "?";
    if (strcmp(name, "zufall") == 0) return "Zufall";
    if (strcmp(name, "heuristik") == 0) return "Heuristik";
    if (strcmp(name, "orakel") == 0) return "Orakel";
    if (strcmp(name, "such") == 0) return "Such";
    if (strcmp(name, "ismcts") == 0) return "ISMCTS";
    if (strcmp(name, "netz") == 0) return "Netz";
    return name;
}

bool bot_create(const char *spec, BotUse use, SeatBot *out, char *err, size_t cap) {
    return bot_create_with(spec, use, NULL, out, err, cap);
}

bool bot_create_with(const char *spec, BotUse use, const BotModels *models, SeatBot *out, char *err, size_t cap) {
    char low[160], name[160];
    size_t n = spec ? strlen(spec) : 0;
    if (n == 0 || n >= sizeof low) {
        snprintf(err, cap, "Unbekannter Bot „%s“ (möglich: %s).", spec ? spec : "", bot_names_text());
        return false;
    }
    for (size_t i = 0; i <= n; i++) low[i] = (char)tolower((unsigned char)spec[i]);
    char *colon = strchr(low, ':');
    const char *params = colon ? colon + 1 : NULL;
    {   /* Parameter in Originalschreibweise (Modellpfade unterscheiden Groß- und Kleinschreibung) */
        const char *oc = strchr(spec, ':');
        if (oc) params = oc + 1;
    }
    if (colon) *colon = 0;
    if (strlen(low) >= sizeof name) {
        snprintf(err, cap, "Unbekannter Bot „%s“ (möglich: %s).", low, bot_names_text());
        return false;
    }
    snprintf(name, sizeof name, "%s", low);
    memset(out, 0, sizeof *out);
    bool searchy = strcmp(name, "such") == 0 || strcmp(name, "ismcts") == 0;
    if (params && !searchy && strcmp(name, "netz") != 0 && strcmp(name, "zufall") != 0 &&
        strcmp(name, "heuristik") != 0 && strcmp(name, "orakel") != 0) {
        snprintf(err, cap, "Unbekannter Bot „%s“ (möglich: %s).", name, bot_names_text());
        return false;
    }
    if (params && !searchy && strcmp(name, "netz") != 0) {
        snprintf(err, cap, "Der Bot „%s“ hat keine Parameter (nur „such“, „ismcts“ und „netz“, z. B. such:samples=400,ziel=eigen).", name);
        return false;
    }
    if (strcmp(name, "zufall") == 0) {
        out->bot = (Bot){.name = "zufall", .detail = "gleichverteilt", .choose = choose_random};
    } else if (strcmp(name, "heuristik") == 0) {
        out->bot = (Bot){.name = "heuristik", .detail = "regelbasiert", .choose = choose_heuristic, .ctx = (void *)heu_params()};
    } else if (strcmp(name, "such") == 0) {
        out->bot = (Bot){.name = "such", .detail = "PIMC", .choose = choose_search};
        out->bot.sp = search_params_default();
        if (use != BOT_FOR_VERGLEICH && models) {
            if (models->policy) {
                out->bot.sp.prior_model = models->policy;
                out->bot.sp.prior_k = SOLO_PRIOR_K;
                out->bot.sp.prior_mass = SOLO_PRIOR_MASS;
            }
            if (models->wert) out->bot.sp.wert_model = models->wert;
        } else if (use != BOT_FOR_VERGLEICH) {   /* gegen Menschen: Standard-Prior und Standard-Wertnetz, falls Modelle da sind */
            search_params_default_prior(&out->bot.sp, SOLO_PRIOR_K, SOLO_PRIOR_MASS);
            search_params_default_wert(&out->bot.sp);
        }
        if (params && !search_params_apply(&out->bot.sp, params, err, cap)) return false;
        search_describe(&out->bot.sp, out->bot.detail_buf, sizeof out->bot.detail_buf);
    } else if (strcmp(name, "ismcts") == 0) {
        out->bot = (Bot){.name = "ismcts", .detail = "ISMCTS", .choose = choose_ismcts};
        out->bot.sp = search_params_default();
        if (params && !search_params_apply(&out->bot.sp, params, err, cap)) return false;
        char d[sizeof out->bot.detail_buf];
        search_describe(&out->bot.sp, d, sizeof d);   /* „PIMC 50 Welten“ → „50 Welten“ (der Name steht davor) */
        snprintf(out->bot.detail_buf, sizeof out->bot.detail_buf, "%.60s", d + 5);
    } else if (strcmp(name, "orakel") == 0) {
        if (use != BOT_FOR_VERGLEICH) {
            snprintf(err, cap,
                     "Der Bot „orakel“ sieht alle Karten und ist nur im Bot-Vergleich erlaubt, nicht gegen Menschen.");
            return false;
        }
        out->bot = (Bot){.name = "orakel", .detail = "perfekte Information", .choose = choose_unusable, .ctx = (void *)heu_params()};
        out->oracle = choose_oracle;
    } else if (strcmp(name, "netz") == 0) {
        /* Parameter aus der Originalangabe (der Pfad des Modells behält seine Groß-/Kleinschreibung) */
        const char *orig = strchr(spec, ':');
        orig = orig ? orig + 1 : NULL;
        char buf[200], *model = NULL;
        double temp = 0;
        if (orig) {
            if (strlen(orig) >= sizeof buf) { snprintf(err, cap, "Parameter zu lang."); return false; }
            snprintf(buf, sizeof buf, "%s", orig);
            char *save = NULL;
            for (char *tok = strtok_r(buf, ", ", &save); tok; tok = strtok_r(NULL, ", ", &save)) {
                char *eq = strchr(tok, '=');
                if (!eq) { snprintf(err, cap, "Parameter „%s“ ohne Wert (erwartet schluessel=wert, z. B. netz:modell=models/netz.wznn).", tok); return false; }
                *eq = 0;
                for (char *q = tok; *q; q++) *q = (char)tolower((unsigned char)*q);
                const char *v = eq + 1;
                if (!strcmp(tok, "modell") || !strcmp(tok, "model")) model = (char *)v;
                else if (!strcmp(tok, "temp")) {
                    char *end;
                    temp = strtod(v, &end);
                    if (*end || !*v || temp < 0 || temp > 100) { snprintf(err, cap, "temp: Zahl von 0 (beste Aktion) bis 100 erwartet, nicht „%s“.", v); return false; }
                } else { snprintf(err, cap, "Unbekannter Parameter „%s“ für „netz“ (möglich: modell, temp).", tok); return false; }
            }
        }
        const NetModel *m;
        if (model && strcmp(model, "aktuell") != 0) m = netmodel_get(model, err, cap);
        else if (!models) m = netmodel_get_current(err, cap);
        else if (!(m = models->policy)) snprintf(err, cap, "Der Bot „netz“ braucht ein Modell (keines geladen).");
        if (!m) return false;
        out->bot = (Bot){.name = "netz", .detail = "Netz", .choose = choose_net, .model = m, .temp = temp};
        snprintf(out->bot.detail_buf, sizeof out->bot.detail_buf, "%.80s%s", m->label, temp > 0 ? ", gezogen" : "");
    } else {
        snprintf(err, cap, "Unbekannter Bot „%s“ (möglich: %s).", name, bot_names_text());
        return false;
    }
    return true;
}

Action seatbot_choose(SeatBot *b, const RoundState *truth, const InfoState *is, Rng *rng) {
    if (b->oracle) return b->oracle(&b->bot, truth, is, rng);
    return b->bot.choose(&b->bot, is, rng);
}
