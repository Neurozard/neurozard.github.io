#include "api.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bots/bot.h"
#include "bots/netmodel.h"
#include "bots/wertmodel.h"
#include "core/sha256.h"
#include "core/sim.h"
#include "notation/card_notation.h"

typedef struct {
    char *s;
    size_t len, cap;
    bool oom;
} Buf;

static void b_reserve(Buf *b, size_t extra) {
    if (b->oom || b->len + extra + 1 <= b->cap) return;
    size_t cap = b->cap ? b->cap : 1024;
    while (cap < b->len + extra + 1) cap *= 2;
    char *n = realloc(b->s, cap);
    if (!n) { b->oom = true; return; }
    b->s = n;
    b->cap = cap;
}

static void b_putn(Buf *b, const char *s, size_t n) {
    b_reserve(b, n);
    if (b->oom) return;
    memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = 0;
}

static void b_puts(Buf *b, const char *s) { b_putn(b, s, strlen(s)); }

static void b_printf(Buf *b, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n > 0) b_putn(b, tmp, (size_t)n < sizeof tmp ? (size_t)n : sizeof tmp - 1);
}

static void b_str(Buf *b, const char *s) {
    b_putn(b, "\"", 1);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { b_putn(b, "\\", 1); b_putn(b, s, 1); }
        else if (c < 0x20) b_printf(b, "\\u%04x", c);
        else b_putn(b, s, 1);
    }
    b_putn(b, "\"", 1);
}

static void b_clear(Buf *b) {
    b->len = 0;
    b->oom = false;
    if (b->s) b->s[0] = 0;
}

static Buf g_out;

static const char *OOM_ANSWER = "{\"protokoll\":1,\"ok\":false,\"fehler\":{\"code\":\"speicher\",\"text\":\"Speicher voll\"}}";

static void begin(bool ok) {
    b_clear(&g_out);
    b_printf(&g_out, "{\"protokoll\":%d,\"ok\":%s", API_PROTOKOLL, ok ? "true" : "false");
}

static const char *finish(void) {
    b_puts(&g_out, "}");
    return g_out.oom ? OOM_ANSWER : g_out.s;
}

static const char *fail(const char *code, const char *fmt, ...) {
    char text[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    begin(false);
    b_puts(&g_out, ",\"fehler\":{\"code\":");
    b_str(&g_out, code);
    b_puts(&g_out, ",\"text\":");
    b_str(&g_out, text);
    b_puts(&g_out, "}");
    return finish();
}

typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;

typedef struct {
    JType t;
    double num;
    bool truth;
    const char *s, *key;
    int slen, klen;
    int child, next;
} JNode;

enum { J_MAX = 128, J_MAX_STAND = 4096, J_DEPTH = 8 };

typedef struct {
    const char *p;
    JNode *n;
    int count, cap;
    bool err;
} JParser;

static void j_ws(JParser *j) {
    while (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r') j->p++;
}

static bool j_string(JParser *j, const char **s, int *len) {
    if (*j->p != '"') return false;
    const char *start = ++j->p;
    while (*j->p && *j->p != '"') {
        if (*j->p == '\\' && j->p[1]) j->p++;
        j->p++;
    }
    if (*j->p != '"') return false;
    *s = start;
    *len = (int)(j->p - start);
    j->p++;
    return true;
}

static int j_value(JParser *j, int depth) {
    j_ws(j);
    if (j->err || j->count >= j->cap || depth > J_DEPTH) { j->err = true; return -1; }
    int id = j->count++;
    JNode *n = &j->n[id];
    memset(n, 0, sizeof *n);
    n->child = n->next = -1;
    char c = *j->p;
    if (c == '{' || c == '[') {
        bool obj = c == '{';
        n->t = obj ? J_OBJ : J_ARR;
        j->p++;
        j_ws(j);
        int last = -1;
        if (*j->p == (obj ? '}' : ']')) { j->p++; return id; }
        for (;;) {
            const char *k = NULL;
            int kl = 0;
            if (obj) {
                j_ws(j);
                if (!j_string(j, &k, &kl)) { j->err = true; return -1; }
                j_ws(j);
                if (*j->p != ':') { j->err = true; return -1; }
                j->p++;
            }
            int v = j_value(j, depth + 1);
            if (v < 0) return -1;
            j->n[v].key = k;
            j->n[v].klen = kl;
            if (last < 0) j->n[id].child = v;
            else j->n[last].next = v;
            last = v;
            j_ws(j);
            if (*j->p == ',') { j->p++; continue; }
            if (*j->p == (obj ? '}' : ']')) { j->p++; return id; }
            j->err = true;
            return -1;
        }
    }
    if (c == '"') {
        n->t = J_STR;
        if (!j_string(j, &n->s, &n->slen)) j->err = true;
        return j->err ? -1 : id;
    }
    if (!strncmp(j->p, "true", 4)) { n->t = J_BOOL; n->truth = true; j->p += 4; return id; }
    if (!strncmp(j->p, "false", 5)) { n->t = J_BOOL; j->p += 5; return id; }
    if (!strncmp(j->p, "null", 4)) { n->t = J_NULL; j->p += 4; return id; }
    char *end;
    n->num = strtod(j->p, &end);
    if (end == j->p) { j->err = true; return -1; }
    n->t = J_NUM;
    j->p = end;
    return id;
}

static int j_get(const JParser *j, int obj, const char *key) {
    if (obj < 0 || j->n[obj].t != J_OBJ) return -1;
    size_t kl = strlen(key);
    for (int c = j->n[obj].child; c >= 0; c = j->n[c].next)
        if ((size_t)j->n[c].klen == kl && !memcmp(j->n[c].key, key, kl)) return c;
    return -1;
}

static bool j_is(const JParser *j, int id, const char *text) {
    return id >= 0 && j->n[id].t == J_STR && (size_t)j->n[id].slen == strlen(text) && !memcmp(j->n[id].s, text, (size_t)j->n[id].slen);
}

static void j_copy(const JParser *j, int id, char *buf, size_t cap) {
    int n = j->n[id].slen < (int)cap - 1 ? j->n[id].slen : (int)cap - 1;
    memcpy(buf, j->n[id].s, (size_t)n);
    buf[n] = 0;
}

/* Regel-Presets. v1 kennt nur ein Regelwerk (RULES.md mit Hausregel R-11 und allen Sonderkarten). */
typedef struct {
    const char *name;
    RuleConfig (*config)(int players);
} Preset;

static const Preset PRESETS[] = {
    {"25-jahre-hausregel", rule_config_default},
};

static const char *const SPECIAL_NAMES[7] = {"drache", "fee", "bombe", "werwolf", "jongleur", "wolke", "gestaltwandler"};
static const char *const SUIT_KEYS[NUM_SUITS] = {"blau", "rot", "gruen", "gelb"};

/* Stufen des Browsers; jede andere Angabe ist eine Bot-Angabe (bots/bot.h). */
static const struct {
    const char *stufe, *spec;
    bool needs_models;
} LEVELS[] = {
    {"leicht", "heuristik", false},
    {"mittel", "netz", true},
    {"schwer", "such:zeit=500ms", true},
};

typedef struct {
    bool active, over;
    int players, human;
    const Preset *preset;
    uint64_t seed;
    Sim sim;
    SeatBot bots[MAX_PLAYERS];
    char level[MAX_PLAYERS][64];
    Buf events;
    int *ev_off;
    int ev_n, ev_cap;
    /* Alle ausgeführten Aktionen (Mensch und Bots) als Index (action_to_index): daraus baut api_import die Partie wieder auf. */
    uint8_t *acts;
    int act_n, act_cap;
    /* Wolke-Änderung der laufenden Runde (es gibt nur eine Wolke): Sitz oder −1, Ansage vorher und nachher. Für die Anzeige
     * „2 → 3“ in api_state und rundenende; folgt aus den Aktionen und wird beim Import mit ihnen neu aufgebaut. */
    int wolke_seat, wolke_from, wolke_to;
} Game;

static Game g_game;
static NetModel *g_policy;
static WertModel *g_wert;

static void card_json(Buf *b, Card c, int var, bool played) {
    if (!card_is_valid(c)) { b_puts(b, "null"); return; }
    CardToken tok = {c, MOD_NONE, SUIT_NONE};
    if (card_is_wizard(c)) tok.card = CARD_WIZARD_FIRST;
    if (card_is_jester(c)) tok.card = CARD_JESTER_FIRST;
    if (played && (c == CARD_JUGGLER || c == CARD_CLOUD) && var >= 0 && var < NUM_SUITS) { tok.mod = MOD_SUIT; tok.suit = (Suit)var; }
    if (played && c == CARD_SHAPESHIFTER) tok.mod = var == GW_AS_JESTER ? MOD_AS_JESTER : MOD_AS_WIZARD;
    char code[CARD_TOKEN_MAX] = "?";
    notation_format_token(&tok, code, sizeof code);
    b_printf(b, "{\"id\":%d,\"code\":", c);
    b_str(b, code);
    b_puts(b, ",\"name\":");
    b_str(b, card_name(c));
    if (tok.mod == MOD_SUIT) b_printf(b, ",\"farbe\":\"%s\"", SUIT_KEYS[var]);
    if (tok.mod == MOD_AS_WIZARD) b_puts(b, ",\"als\":\"wizard\"");
    if (tok.mod == MOD_AS_JESTER) b_puts(b, ",\"als\":\"narr\"");
    b_puts(b, "}");
}

static void trump_json(Buf *b, int phase, int trump) {
    if (phase == PHASE_TRUMP_CHOICE || phase == PHASE_WEREWOLF_CHOICE) b_puts(b, "null");
    else if (trump == SUIT_NONE) b_puts(b, "\"kein\"");
    else b_printf(b, "\"%s\"", SUIT_KEYS[trump]);
}

static void ints_json(Buf *b, const int *v, int n) {
    b_puts(b, "[");
    for (int i = 0; i < n; i++) b_printf(b, "%s%d", i ? "," : "", v[i]);
    b_puts(b, "]");
}

static const char *phase_key(int phase) {
    switch (phase) {
    case PHASE_TRUMP_CHOICE: return "trumpfwahl";
    case PHASE_WEREWOLF_CHOICE: return "werwolf";
    case PHASE_BIDDING: return "ansage";
    case PHASE_PLAY: return "spiel";
    case PHASE_JUGGLER_PASS: return "weitergabe";
    case PHASE_CLOUD_ADJUST: return "wolke";
    default: return "rundenende";
    }
}

/* Ein Ereignis anhängen: `body` ist der Inhalt des Objekts ohne Klammern und ohne Nummer. */
static void event_add(const char *body) {
    Game *g = &g_game;
    if (g->ev_n == g->ev_cap) {
        int cap = g->ev_cap ? 2 * g->ev_cap : 256;
        int *n = realloc(g->ev_off, sizeof *n * (size_t)cap);
        if (!n) { g->events.oom = true; return; }
        g->ev_off = n;
        g->ev_cap = cap;
    }
    g->ev_off[g->ev_n] = (int)g->events.len;
    b_printf(&g->events, "{\"n\":%d,", g->ev_n);
    b_puts(&g->events, body);
    b_puts(&g->events, "}");
    b_putn(&g->events, "", 1);   /* jedes Ereignis endet mit NUL: so lässt es sich einzeln ausgeben */
    g->ev_n++;
}

static Buf g_tmp;

static void tmp_begin(void) { b_clear(&g_tmp); }

/* Die Wolke-Änderung als JSON: null oder {"spieler":…,"von":…,"auf":…}. */
static void wolke_json(Buf *b) {
    const Game *g = &g_game;
    if (g->wolke_seat < 0) b_puts(b, "null");
    else b_printf(b, "{\"spieler\":%d,\"von\":%d,\"auf\":%d}", g->wolke_seat, g->wolke_from, g->wolke_to);
}

static void emit_round_start(void) {
    const RoundState *r = &g_game.sim.r;
    g_game.wolke_seat = -1;
    tmp_begin();
    b_printf(&g_tmp, "\"typ\":\"rundenstart\",\"runde\":%d,\"geber\":%d,\"trumpfkarte\":", r->round, r->dealer);
    card_json(&g_tmp, r->trump_card, -1, false);
    b_puts(&g_tmp, ",\"trumpf\":");
    trump_json(&g_tmp, r->phase, r->trump);
    if (r->werewolf_player != NO_PLAYER) b_printf(&g_tmp, ",\"werwolf\":%d", r->werewolf_player);
    else b_puts(&g_tmp, ",\"werwolf\":null");
    event_add(g_tmp.s);
}

static void emit_action(const RoundEvent *ev_true) {
    Game *g = &g_game;
    RoundEvent v;
    event_view_for(ev_true, g->human, &v);
    int n = g->players;
    tmp_begin();
    switch (v.phase) {
    case PHASE_TRUMP_CHOICE:
    case PHASE_WEREWOLF_CHOICE:
        b_printf(&g_tmp, "\"typ\":\"%s\",\"spieler\":%d,\"trumpf\":", v.phase == PHASE_TRUMP_CHOICE ? "trumpf" : "werwolf", v.actor);
        trump_json(&g_tmp, PHASE_BIDDING, v.action.arg == TRUMP_ARG_NONE ? SUIT_NONE : v.action.arg);
        break;
    case PHASE_BIDDING:
        b_printf(&g_tmp, "\"typ\":\"ansage\",\"spieler\":%d,\"wert\":%d", v.actor, v.action.arg);
        break;
    case PHASE_PLAY:
        b_printf(&g_tmp, "\"typ\":\"karte\",\"spieler\":%d,\"karte\":", v.actor);
        card_json(&g_tmp, v.card, v.action.arg, true);
        break;
    case PHASE_JUGGLER_PASS:
        b_printf(&g_tmp, "\"typ\":\"weitergabe\",\"spieler\":%d,\"karte\":", v.actor);
        card_json(&g_tmp, v.actor == g->human ? v.card : CARD_NONE, -1, false);
        break;
    case PHASE_CLOUD_ADJUST:
        g->wolke_seat = v.actor;
        g->wolke_from = v.bid_after - v.action.arg;
        g->wolke_to = v.bid_after;
        b_printf(&g_tmp, "\"typ\":\"wolke\",\"spieler\":%d,\"delta\":%d,\"von\":%d,\"ansage\":%d", v.actor, v.action.arg, g->wolke_from,
                 v.bid_after);
        break;
    default: return;
    }
    event_add(g_tmp.s);
    if (v.trick_done) {
        tmp_begin();
        b_printf(&g_tmp, "\"typ\":\"stich\",\"eroeffner\":%d,\"gewinner\":%d,\"bombe\":%s,\"karten\":[", v.trick_leader, v.trick_winner,
                 v.trick_bombed ? "true" : "false");
        for (int i = 0; i < n; i++) {
            b_printf(&g_tmp, "%s{\"spieler\":%d,\"karte\":", i ? "," : "", (v.trick_leader + i) % n);
            card_json(&g_tmp, v.trick_cards[i], v.trick_vars[i], true);
            b_puts(&g_tmp, "}");
        }
        b_puts(&g_tmp, "]");
        event_add(g_tmp.s);
    }
    if (v.pass_done) {
        int h = g->human;
        tmp_begin();
        b_puts(&g_tmp, "\"typ\":\"tausch\",\"gegeben\":");
        card_json(&g_tmp, v.passed[h], -1, false);
        b_puts(&g_tmp, ",\"erhalten\":");
        card_json(&g_tmp, v.passed[(h + n - 1) % n], -1, false);
        event_add(g_tmp.s);
    }
}

/* Nach jeder Aktion: beendete Runde verbuchen, nächste austeilen oder die Partie beenden. */
static bool advance(void) {
    Game *g = &g_game;
    if (!round_is_over(&g->sim.r)) return true;
    int pts[MAX_PLAYERS], bids[MAX_PLAYERS], won[MAX_PLAYERS], total[MAX_PLAYERS];
    round_scores(&g->sim.r, pts);
    for (int p = 0; p < g->players; p++) {
        bids[p] = g->sim.r.bids[p];
        won[p] = g->sim.r.tricks_won[p];
    }
    int round = g->sim.r.round;
    sim_finish_round(&g->sim);
    for (int p = 0; p < g->players; p++) total[p] = g->sim.g.points[p];
    tmp_begin();
    b_printf(&g_tmp, "\"typ\":\"rundenende\",\"runde\":%d,\"ansagen\":", round);
    ints_json(&g_tmp, bids, g->players);
    b_puts(&g_tmp, ",\"stiche\":");
    ints_json(&g_tmp, won, g->players);
    b_puts(&g_tmp, ",\"punkte\":");
    ints_json(&g_tmp, pts, g->players);
    b_puts(&g_tmp, ",\"gesamt\":");
    ints_json(&g_tmp, total, g->players);
    b_puts(&g_tmp, ",\"wolke\":");
    wolke_json(&g_tmp);
    event_add(g_tmp.s);
    if (game_is_over(&g->sim.g)) {
        g->over = true;
        unsigned m = game_winner_mask(&g->sim.g);
        tmp_begin();
        b_puts(&g_tmp, "\"typ\":\"spielende\",\"gesamt\":");
        ints_json(&g_tmp, total, g->players);
        b_puts(&g_tmp, ",\"sieger\":[");
        for (int p = 0, k = 0; p < g->players; p++)
            if (m >> p & 1) b_printf(&g_tmp, "%s%d", k++ ? "," : "", p);
        b_puts(&g_tmp, "]");
        event_add(g_tmp.s);
        return true;
    }
    if (!sim_start_round(&g->sim)) return false;
    emit_round_start();
    return true;
}

static void events_json(Buf *b, int from) {
    b_puts(b, "[");
    for (int i = from; i < g_game.ev_n; i++) {
        if (i > from) b_puts(b, ",");
        b_puts(b, g_game.events.s + g_game.ev_off[i]);
    }
    b_puts(b, "]");
}

static int to_move(void) {
    const Game *g = &g_game;
    if (!g->active || g->over || round_is_over(&g->sim.r)) return -1;
    return g->sim.r.current;
}

/* Antwort auf apply/bot_step: neue Ereignisse und wer jetzt dran ist. */
static const char *moved(int from) {
    begin(true);
    int cur = to_move();
    b_printf(&g_out, ",\"amZug\":%d,\"menschAmZug\":%s,\"spielende\":%s,\"ereignisse\":", cur, cur == g_game.human ? "true" : "false",
             g_game.over ? "true" : "false");
    events_json(&g_out, from);
    return finish();
}

static void game_release(Game *g) {
    free(g->events.s);
    free(g->ev_off);
    free(g->acts);
    memset(g, 0, sizeof *g);
}

/* Laufende Suche eines Bots (api_bot_begin … api_bot_slice), NULL ohne. Sie gehört zu g_game und endet mit jeder neuen Partie. */
static SearchJob *g_job;
static int g_job_seat;

static void job_cancel(void) {
    search_cancel(g_job);
    g_job = NULL;
}

static void game_free(void) {
    job_cancel();
    game_release(&g_game);
}

/* Führt eine (legale) Aktion aus, merkt sie für api_export und schreibt die Ereignisse. false bei internem Fehler oder ohne Speicher. */
static bool execute(Action a) {
    Game *g = &g_game;
    int idx = action_to_index(a);
    if (idx < 0 || idx >= NUM_ACTIONS) return false;
    if (g->act_n == g->act_cap) {
        int cap = g->act_cap ? 2 * g->act_cap : 512;
        uint8_t *n = realloc(g->acts, (size_t)cap);
        if (!n) return false;
        g->acts = n;
        g->act_cap = cap;
    }
    RoundEvent ev;
    if (!sim_step(&g->sim, a, &ev)) return false;
    g->acts[g->act_n++] = (uint8_t)idx;
    emit_action(&ev);
    return advance() && !g->events.oom;
}

/* Zufall eines Bots für seine nächste Entscheidung: nur aus Seed, Sitz und Zahl der bisherigen Aktionen. So hängt kein Zustand
 * zwischen den Entscheidungen, und eine aus dem Spielstand wiederhergestellte Partie geht genauso weiter wie ohne Unterbrechung.
 * SplitMix64 nacheinander über alle drei Werte (jeder Wert geht in einen voll gemischten Zustand ein); die Konstante trennt die
 * Ableitung von den anderen aus dem Seed (erster Geber, Rundenverteilung). */
static uint64_t bot_rng_seed(uint64_t seed, int seat, int actions) {
    uint64_t s = seed ^ 0x426F745A75666131ULL;   /* „BotZufa1“ */
    s = splitmix64_next(&s) ^ (uint64_t)seat;
    s = splitmix64_next(&s) ^ (uint64_t)actions;
    return splitmix64_next(&s);
}

static void bot_rng(Rng *rng, int seat) { rng_seed(rng, bot_rng_seed(g_game.seed, seat, g_game.act_n)); }

const char *api_load_models(const uint8_t *policy, size_t policy_len, const uint8_t *wert, size_t wert_len) {
    char err[300];
    NetModel *p = netmodel_from_mem(policy, policy_len, "Policy-Netz", err, sizeof err);
    if (!p) return fail("modell", "%s", err);
    WertModel *w = wertmodel_from_mem(wert, wert_len, "Wertnetz", err, sizeof err);
    if (!w) {
        netmodel_free(p);
        return fail("modell", "%s", err);
    }
    /* Bots einer laufenden Partie können auf alte Modelle zeigen. Beim ersten Laden gibt es keine: Eine Partie „leicht“ läuft weiter,
     * während die Modelle im Hintergrund kommen. */
    job_cancel();   /* eine laufende Suche zeigt auf die alten Modelle */
    if (g_game.active && g_policy) game_free();
    netmodel_free(g_policy);
    wertmodel_free(g_wert);
    g_policy = p;
    g_wert = w;
    begin(true);
    b_printf(&g_out, ",\"policy\":{\"generation\":%u,\"architektur\":\"%s\"},\"wert\":{\"generation\":%u,\"architektur\":\"%s\"}",
             p->generation, p->arch, w->generation, w->arch);
    return finish();
}

static bool parse_seed(const JParser *j, int id, uint64_t *out) {
    if (id < 0) return false;
    if (j->n[id].t == J_NUM) {
        double d = j->n[id].num;
        if (d < 0 || d > 9007199254740991.0 || d != (double)(uint64_t)d) return false;
        *out = (uint64_t)d;
        return true;
    }
    if (j->n[id].t != J_STR || j->n[id].slen == 0 || j->n[id].slen > 20) return false;
    uint64_t v = 0;
    for (int i = 0; i < j->n[id].slen; i++) {
        char c = j->n[id].s[i];
        if (c < '0' || c > '9') return false;
        uint64_t d = (uint64_t)(c - '0');
        if (v > (UINT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    *out = v;
    return true;
}

static const char *check_rules(const JParser *j, int regeln, const Preset **out) {
    *out = &PRESETS[0];
    if (regeln < 0) return NULL;
    if (j->n[regeln].t != J_OBJ) return "„regeln“ muss ein Objekt sein.";
    int pr = j_get(j, regeln, "preset");
    if (pr < 0) return "„regeln.preset“ fehlt.";
    *out = NULL;
    for (size_t i = 0; i < sizeof PRESETS / sizeof PRESETS[0]; i++)
        if (j_is(j, pr, PRESETS[i].name)) *out = &PRESETS[i];
    if (!*out) return "Unbekanntes Regel-Preset. Diese Version kennt nur „25-jahre-hausregel“.";
    int va = j_get(j, regeln, "varianten");
    if (va >= 0 && (j->n[va].t != J_ARR || j->n[va].child >= 0)) return "Regelvarianten gibt es in dieser Version noch nicht („varianten“ muss leer sein).";
    int sk = j_get(j, regeln, "sonderkarten");
    if (sk >= 0) {
        if (j->n[sk].t != J_ARR) return "„sonderkarten“ muss eine Liste sein.";
        unsigned seen = 0;
        for (int c = j->n[sk].child; c >= 0; c = j->n[c].next) {
            int k = -1;
            for (int i = 0; i < 7; i++)
                if (j_is(j, c, SPECIAL_NAMES[i])) k = i;
            if (k < 0 || (seen >> k & 1)) return "„sonderkarten“ enthält einen unbekannten oder doppelten Namen.";
            seen |= 1u << k;
        }
        if (seen != SPECIAL_MASK_ALL)
            return "Dieses Preset spielt mit allen sieben Sonderkarten; eine Auswahl gibt es in dieser Version noch nicht.";
    }
    return NULL;
}

typedef struct {
    int players, human;
    uint64_t seed;
    const Preset *preset;
    char level[MAX_PLAYERS][64];
} GameCfg;

/* Liest „spieler“, „mensch“ und „stufen“ aus dem Objekt `obj` (api_new_game, Spielstand). NULL oder die Fehlerantwort. */
static const char *read_seats(const JParser *j, int obj, GameCfg *c) {
    int sp = j_get(j, obj, "spieler");
    if (sp < 0 || j->n[sp].t != J_NUM || j->n[sp].num != (int)j->n[sp].num || j->n[sp].num < MIN_PLAYERS || j->n[sp].num > MAX_PLAYERS)
        return fail("konfiguration", "„spieler“ muss eine Zahl von 3 bis 6 sein.");
    int players = c->players = (int)j->n[sp].num;
    c->human = 0;
    int hm = j_get(j, obj, "mensch");
    if (hm >= 0) {
        if (j->n[hm].t != J_NUM || j->n[hm].num != (int)j->n[hm].num || j->n[hm].num < 0 || j->n[hm].num >= players)
            return fail("konfiguration", "„mensch“ muss ein Sitz von 0 bis %d sein.", players - 1);
        c->human = (int)j->n[hm].num;
    }
    memset(c->level, 0, sizeof c->level);
    int st = j_get(j, obj, "stufen");
    if (st < 0) {
        for (int p = 0; p < players; p++)
            if (p != c->human) snprintf(c->level[p], sizeof c->level[p], "leicht");
    } else if (j->n[st].t == J_STR) {
        for (int p = 0; p < players; p++)
            if (p != c->human) j_copy(j, st, c->level[p], sizeof c->level[p]);
    } else if (j->n[st].t == J_ARR) {
        int nlev = 0;
        for (int cur = j->n[st].child; cur >= 0; cur = j->n[cur].next) nlev++;
        if (nlev != players - 1) return fail("konfiguration", "„stufen“ braucht %d Einträge (einen je Bot) oder einen Text für alle.", players - 1);
        int cur = j->n[st].child;
        for (int p = 0; p < players; p++) {
            if (p == c->human) continue;
            if (j->n[cur].t != J_STR) return fail("konfiguration", "Jede Stufe muss ein Text sein.");
            j_copy(j, cur, c->level[p], sizeof c->level[p]);
            cur = j->n[cur].next;
        }
    } else {
        return fail("konfiguration", "„stufen“ muss ein Text oder eine Liste sein.");
    }
    return NULL;
}

/* Legt die Partie an (ersetzt eine laufende) und teilt die erste Runde aus. NULL oder die Fehlerantwort; schlägt das Anlegen der
 * Bots fehl, bleibt die laufende Partie unberührt. */
static const char *start_game(const GameCfg *c) {
    SeatBot bots[MAX_PLAYERS];
    BotModels models = {g_policy, g_wert};
    for (int p = 0; p < c->players; p++) {
        if (p == c->human) continue;
        const char *spec = c->level[p];
        for (size_t i = 0; i < sizeof LEVELS / sizeof LEVELS[0]; i++) {
            if (strcmp(c->level[p], LEVELS[i].stufe) != 0) continue;
            if (LEVELS[i].needs_models && (!g_policy || !g_wert))
                return fail("modell", "Die Stufe „%s“ braucht die Modelle (erst api_load_models).", LEVELS[i].stufe);
            spec = LEVELS[i].spec;
        }
        char err[300];
        if (!bot_create_with(spec, BOT_FOR_SOLO, &models, &bots[p], err, sizeof err)) return fail("stufe", "Sitz %d: %s", p, err);
    }

    game_free();
    Game *g = &g_game;
    g->players = c->players;
    g->human = c->human;
    g->preset = c->preset;
    g->seed = c->seed;
    memcpy(g->bots, bots, sizeof bots);
    memcpy(g->level, c->level, sizeof c->level);
    RuleConfig cfg = c->preset->config(c->players);
    uint64_t fd = c->seed;
    int first_dealer = (int)(splitmix64_next(&fd) % (uint64_t)c->players);
    if (sim_init(&g->sim, &cfg, first_dealer, c->seed, (1u << c->players) - 1) != SETUP_OK) return fail("intern", "Partie lässt sich nicht anlegen.");
    if (!sim_start_round(&g->sim)) return fail("intern", "Runde lässt sich nicht austeilen.");
    g->active = true;
    emit_round_start();
    return NULL;
}

const char *api_new_game(const char *config_json) {
    static JNode nodes[J_MAX];
    JParser j = {.p = config_json ? config_json : "", .n = nodes, .cap = J_MAX};
    int root = j_value(&j, 0);
    j_ws(&j);
    if (root < 0 || j.err || *j.p || j.n[root].t != J_OBJ) return fail("konfiguration", "Die Konfiguration ist kein gültiges JSON-Objekt.");
    GameCfg c;
    const char *err = read_seats(&j, root, &c);
    if (err) return err;
    if (!parse_seed(&j, j_get(&j, root, "seed"), &c.seed))
        return fail("konfiguration", "„seed“ fehlt oder ist ungültig (ganze Zahl ab 0; größer als 2^53 als Text).");
    const char *why = check_rules(&j, j_get(&j, root, "regeln"), &c.preset);
    if (why) return fail("regeln", "%s", why);
    if ((err = start_game(&c)) != NULL) return err;
    begin(true);
    b_printf(&g_out, ",\"amZug\":%d,\"menschAmZug\":%s", to_move(), to_move() == c.human ? "true" : "false");
    return finish();
}

static void rules_json(Buf *b) {
    b_puts(b, "{\"preset\":");
    b_str(b, g_game.preset->name);
    const RuleConfig *c = &g_game.sim.g.cfg;
    b_printf(b, ",\"hausregel\":%s,\"varianten\":[],\"sonderkarten\":[", c->house_rule ? "true" : "false");
    for (int i = 0, k = 0; i < 7; i++)
        if (c->special_mask >> i & 1) b_printf(b, "%s\"%s\"", k++ ? "," : "", SPECIAL_NAMES[i]);
    b_puts(b, "]}");
}

const char *api_state(void) {
    Game *g = &g_game;
    if (!g->active) return fail("keine_partie", "Es läuft keine Partie (erst api_new_game).");
    const InfoState *is = &g->sim.info[g->human];
    int n = g->players;
    begin(true);
    b_printf(&g_out, ",\"spieler\":%d,\"mensch\":%d,\"runde\":%d,\"runden\":%d,\"geber\":%d", n, g->human, is->round, g->sim.g.rounds_total,
             is->dealer);
    b_printf(&g_out, ",\"phase\":\"%s\",\"amZug\":%d,\"menschAmZug\":%s,\"spielende\":%s", g->over ? "spielende" : phase_key(is->phase), to_move(),
             to_move() == g->human ? "true" : "false", g->over ? "true" : "false");
    b_puts(&g_out, ",\"regeln\":");
    rules_json(&g_out);
    b_puts(&g_out, ",\"teilnehmer\":[");
    for (int p = 0; p < n; p++) {
        b_printf(&g_out, "%s{\"sitz\":%d,\"mensch\":%s", p ? "," : "", p, p == g->human ? "true" : "false");
        if (p != g->human) {
            char label[96];
            bot_label(&g->bots[p].bot, label, sizeof label);
            b_puts(&g_out, ",\"stufe\":");
            b_str(&g_out, g->level[p]);
            b_puts(&g_out, ",\"bot\":");
            b_str(&g_out, label);
        }
        b_puts(&g_out, "}");
    }
    int total[MAX_PLAYERS];
    for (int p = 0; p < n; p++) total[p] = g->sim.g.points[p];
    b_puts(&g_out, "],\"punkte\":");
    ints_json(&g_out, total, n);
    if (g->over) {
        unsigned m = game_winner_mask(&g->sim.g);
        b_puts(&g_out, ",\"sieger\":[");
        for (int p = 0, k = 0; p < n; p++)
            if (m >> p & 1) b_printf(&g_out, "%s%d", k++ ? "," : "", p);
        b_puts(&g_out, "]");
        return finish();
    }
    b_puts(&g_out, ",\"trumpfkarte\":");
    card_json(&g_out, is->trump_card, -1, false);
    b_puts(&g_out, ",\"trumpf\":");
    trump_json(&g_out, is->phase, is->trump);
    if (is->werewolf_player != NO_PLAYER) b_printf(&g_out, ",\"werwolf\":%d", is->werewolf_player);
    else b_puts(&g_out, ",\"werwolf\":null");
    b_puts(&g_out, ",\"hand\":[");
    Card c;
    int k = 0;
    CS_FOREACH(c, is->hand) {
        if (k++) b_puts(&g_out, ",");
        card_json(&g_out, c, -1, false);
    }
    b_puts(&g_out, "],\"weitergabe\":");
    card_json(&g_out, is->pass_pick, -1, false);
    b_puts(&g_out, ",\"ansagen\":[");
    for (int p = 0; p < n; p++) {
        if (p) b_puts(&g_out, ",");
        /* Die Engine hält offene Ansagen als 0; ob ein Sitz schon angesagt hat, folgt aus der Reihenfolge ab dem Platz nach dem Geber. */
        if ((p - is->dealer - 1 + n) % n >= is->bids_made) b_puts(&g_out, "null");
        else b_printf(&g_out, "%d", is->bids[p]);
    }
    int won[MAX_PLAYERS], now[MAX_PLAYERS];
    for (int p = 0; p < n; p++) won[p] = is->tricks_won[p];
    infostate_scores(is, now);
    b_puts(&g_out, "],\"wolke\":");
    wolke_json(&g_out);
    b_puts(&g_out, ",\"stiche\":");
    ints_json(&g_out, won, n);
    b_puts(&g_out, ",\"rundenstand\":");
    ints_json(&g_out, now, n);
    b_printf(&g_out, ",\"stich\":{\"eroeffner\":%d,\"farbe\":", is->leader);
    if (is->trick_suit == SUIT_NONE) b_puts(&g_out, "null");
    else b_printf(&g_out, "\"%s\"", SUIT_KEYS[is->trick_suit]);
    b_printf(&g_out, ",\"frei\":%s,\"karten\":[", is->trick_free ? "true" : "false");
    for (int i = 0; i < is->trick_len; i++) {
        b_printf(&g_out, "%s{\"spieler\":%d,\"karte\":", i ? "," : "", (is->leader + i) % n);
        card_json(&g_out, is->trick_card[i], is->trick_var[i], true);
        b_puts(&g_out, "}");
    }
    b_puts(&g_out, "]},\"letzterStich\":");
    if (is->tricks_played == 0) {
        b_puts(&g_out, "null");
    } else {
        const TrickRecord *t = &is->tricks[is->tricks_played - 1];
        b_printf(&g_out, "{\"eroeffner\":%d,\"gewinner\":%d,\"bombe\":%s,\"karten\":[", t->leader, t->winner, t->bombed ? "true" : "false");
        for (int i = 0; i < n; i++) {
            b_printf(&g_out, "%s{\"spieler\":%d,\"karte\":", i ? "," : "", (t->leader + i) % n);
            card_json(&g_out, t->cards[i], t->vars[i], true);
            b_puts(&g_out, "}");
        }
        b_puts(&g_out, "]}");
    }
    return finish();
}

static void action_json(Buf *b, Action a, int phase, int bid_now) {
    int id = action_to_index(a);
    char text[96];
    const char *typ = "karte";
    switch (a.type) {
    case ACT_PLAY:
        if (a.card == CARD_JUGGLER || a.card == CARD_CLOUD) snprintf(text, sizeof text, "%s als %s spielen", card_name(a.card), suit_name(a.arg));
        else if (a.card == CARD_SHAPESHIFTER) snprintf(text, sizeof text, "Gestaltwandler als %s spielen", a.arg == GW_AS_JESTER ? "Narr" : "Zauberer");
        else snprintf(text, sizeof text, "%s spielen", card_name(a.card));
        break;
    case ACT_TRUMP:
        typ = phase == PHASE_WEREWOLF_CHOICE ? "werwolf" : "trumpf";
        if (a.arg == TRUMP_ARG_NONE) snprintf(text, sizeof text, "Kein Trumpf");
        else snprintf(text, sizeof text, "Trumpf %s", suit_name(a.arg));
        break;
    case ACT_PASS:
        typ = "weitergabe";
        snprintf(text, sizeof text, "%s weitergeben", card_name(a.card));
        break;
    case ACT_CLOUD:
        typ = "wolke";
        snprintf(text, sizeof text, "Ansage %s auf %d", a.arg > 0 ? "erhöhen" : "senken", bid_now + a.arg);
        break;
    case ACT_BID:
        typ = "ansage";
        snprintf(text, sizeof text, a.arg == 1 ? "1 Stich ansagen" : "%d Stiche ansagen", a.arg);
        break;
    default: snprintf(text, sizeof text, "?"); break;
    }
    b_printf(b, "{\"id\":%d,\"typ\":\"%s\",\"text\":", id, typ);
    b_str(b, text);
    if (a.type == ACT_PLAY || a.type == ACT_PASS) {
        b_puts(b, ",\"karte\":");
        card_json(b, a.card, a.arg, a.type == ACT_PLAY);
    }
    if (a.type == ACT_TRUMP) {
        b_puts(b, ",\"trumpf\":");
        trump_json(b, PHASE_BIDDING, a.arg == TRUMP_ARG_NONE ? SUIT_NONE : a.arg);
    }
    if (a.type == ACT_BID) b_printf(b, ",\"wert\":%d", a.arg);
    if (a.type == ACT_CLOUD) b_printf(b, ",\"delta\":%d", a.arg);
    b_puts(b, "}");
}

const char *api_legal(void) {
    Game *g = &g_game;
    if (!g->active) return fail("keine_partie", "Es läuft keine Partie (erst api_new_game).");
    const InfoState *is = &g->sim.info[g->human];
    Action legal[MAX_LEGAL_ACTIONS];
    int n = to_move() == g->human ? infostate_legal_own_actions(is, legal) : 0;
    begin(true);
    b_printf(&g_out, ",\"menschAmZug\":%s,\"phase\":\"%s\",\"aktionen\":[", n > 0 ? "true" : "false",
             g->over ? "spielende" : phase_key(is->phase));
    int bid_now = is->phase == PHASE_CLOUD_ADJUST ? is->bids[is->leader] : 0;
    for (int i = 0; i < n; i++) {
        if (i) b_puts(&g_out, ",");
        action_json(&g_out, legal[i], is->phase, bid_now);
    }
    b_puts(&g_out, "],\"gesperrt\":[");
    if (n > 0 && is->phase == PHASE_BIDDING) {
        int sum = 0;
        for (int p = 0; p < g->players; p++)
            if (is->bids[p] >= 0) sum += is->bids[p];
        for (int b = 0, k = 0; b <= is->round; b++) {
            bool ok = false;
            for (int i = 0; i < n; i++) ok |= legal[i].arg == b;
            if (ok) continue;
            b_printf(&g_out, "%s{\"typ\":\"ansage\",\"wert\":%d,\"grund\":", k++ ? "," : "", b);
            char why[160];
            snprintf(why, sizeof why, "Hausregel: Die Summe aller Ansagen darf nicht %d (die Zahl der Stiche) ergeben; bisher angesagt: %d.",
                     is->round, sum);
            b_str(&g_out, why);
            b_puts(&g_out, "}");
        }
    }
    b_puts(&g_out, "]");
    return finish();
}

const char *api_apply(int aktion) {
    Game *g = &g_game;
    if (!g->active) return fail("keine_partie", "Es läuft keine Partie (erst api_new_game).");
    if (g->over) return fail("spiel_vorbei", "Die Partie ist beendet.");
    if (to_move() != g->human) return fail("nicht_am_zug", "Du bist nicht am Zug (Spieler %d ist dran).", to_move());
    Action a = action_from_index(aktion);
    Action legal[MAX_LEGAL_ACTIONS];
    int n = infostate_legal_own_actions(&g->sim.info[g->human], legal);
    bool found = false;
    for (int i = 0; i < n; i++) found |= a.type != ACT_NONE && action_equal(legal[i], a);
    if (!found || !round_is_legal(&g->sim.r, a)) return fail("illegale_aktion", "Die Aktion %d ist jetzt nicht erlaubt.", aktion);
    int from = g->ev_n;
    if (!execute(a)) return fail("intern", "Interner Fehler beim Ausführen.");
    return moved(from);
}

/* Führt die Aktion des Bots auf Sitz p aus. */
static const char *bot_execute(int p, Action a) {
    if (!round_is_legal(&g_game.sim.r, a)) return fail("intern", "Bot auf Sitz %d wählte eine illegale Aktion.", p);
    int from = g_game.ev_n;
    if (!execute(a)) return fail("intern", "Interner Fehler beim Ausführen.");
    return moved(from);
}

const char *api_bot_begin(int zeit_ms) {
    Game *g = &g_game;
    if (!g->active) return fail("keine_partie", "Es läuft keine Partie (erst api_new_game).");
    if (g->over) return fail("spiel_vorbei", "Die Partie ist beendet.");
    if (g_job) return fail("suche_laeuft", "Der Bot auf Sitz %d rechnet noch (api_bot_slice).", g_job_seat);
    int p = to_move();
    if (p == g->human) return fail("mensch_am_zug", "Der Mensch ist am Zug.");
    SeatBot bot = g->bots[p];
    if (strcmp(g->level[p], "schwer") == 0) {
        if (zeit_ms < API_BEDENKZEIT_MIN) zeit_ms = API_BEDENKZEIT_MIN;
        bot.bot.sp.time_ms = zeit_ms > API_BEDENKZEIT_MAX ? API_BEDENKZEIT_MAX : zeit_ms;
    }
    Rng rng;
    bot_rng(&rng, p);
    Action a;
    SearchJob *j = seatbot_begin(&bot, &g->sim.r, &g->sim.info[p], &rng, &a);
    if (!j) return bot_execute(p, a);
    g_job = j;
    g_job_seat = p;
    begin(true);
    b_printf(&g_out, ",\"rechnet\":true,\"welten\":%d", search_job_worlds(j));
    return finish();
}

const char *api_bot_slice(int scheibe_ms, int beeilen) {
    if (!g_job) return fail("keine_suche", "Es läuft keine Suche (erst api_bot_begin).");
    if (beeilen) search_hurry(g_job);
    if (!search_step(g_job, scheibe_ms > 0 ? scheibe_ms : 0)) {
        begin(true);
        b_printf(&g_out, ",\"rechnet\":true,\"welten\":%d", search_job_worlds(g_job));
        return finish();
    }
    SearchJob *j = g_job;
    g_job = NULL;
    int p = g_job_seat;
    return bot_execute(p, seatbot_end(j, &g_game.sim.info[p]));
}

const char *api_bot_step(int zeit_ms) {
    if (g_job) return api_bot_begin(zeit_ms);   /* Fehler „suche_laeuft“; die fremde Suche bleibt unberührt */
    const char *r = api_bot_begin(zeit_ms);
    while (g_job) r = api_bot_slice(0, 0);
    return r;
}

const char *api_events_since(int n) {
    if (!g_game.active) return fail("keine_partie", "Es läuft keine Partie (erst api_new_game).");
    if (n < 0 || n > g_game.ev_n) return fail("bereich", "Ereignisnummer %d außerhalb 0 bis %d.", n, g_game.ev_n);
    begin(true);
    b_printf(&g_out, ",\"anzahl\":%d,\"ereignisse\":", g_game.ev_n);
    events_json(&g_out, n);
    return finish();
}

const char *api_sha256(const uint8_t *data, size_t len) {
    Sha256 s;
    uint8_t d[32];
    char hex[65];
    sha256_init(&s);
    sha256_update(&s, data, len);
    sha256_final(&s, d);
    sha256_hex(d, hex);
    begin(true);
    b_printf(&g_out, ",\"sha256\":\"%s\"", hex);
    return finish();
}

/* --- Spielstand (Export/Import) --------------------------------------------------------------------------------------------- */

static void stand_json(Buf *b) {
    const Game *g = &g_game;
    b_printf(b, "{\"format\":%d,\"preset\":", API_SPIELSTAND_FORMAT);
    b_str(b, g->preset->name);
    b_printf(b, ",\"config\":{\"spieler\":%d,\"mensch\":%d,\"stufen\":[", g->players, g->human);
    for (int p = 0, k = 0; p < g->players; p++) {
        if (p == g->human) continue;
        if (k++) b_puts(b, ",");
        b_str(b, g->level[p]);
    }
    b_printf(b, "]},\"seed\":\"%llu\",\"aktionen\":[", (unsigned long long)g->seed);
    for (int i = 0; i < g->act_n; i++) b_printf(b, "%s%d", i ? "," : "", g->acts[i]);
    b_puts(b, "]}");
}

const char *api_export(void) {
    const Game *g = &g_game;
    if (!g->active) return fail("keine_partie", "Es läuft keine Partie (erst api_new_game).");
    begin(true);
    b_printf(&g_out, ",\"runde\":%d,\"runden\":%d,\"spieler\":%d,\"spielende\":%s,\"stand\":", g->sim.r.round, g->sim.g.rounds_total, g->players,
             g->over ? "true" : "false");
    stand_json(&g_out);
    return finish();
}

/* Prüft den Aufbau des Spielstands, ohne die laufende Partie anzurühren. NULL oder die Fehlerantwort; *acts zeigt auf die Liste. */
static const char *read_stand(const JParser *j, int root, GameCfg *c, int *acts) {
    if (root < 0 || j->err || *j->p || j->n[root].t != J_OBJ)
        return fail("spielstand", "Der Spielstand ist kein vollständiges JSON-Objekt (abgeschnitten oder beschädigt).");
    int fm = j_get(j, root, "format");
    if (fm < 0 || j->n[fm].t != J_NUM) return fail("spielstand", "Dem Spielstand fehlt „format“.");
    if (j->n[fm].num != API_SPIELSTAND_FORMAT)
        return fail("format", "Spielstand im Format %g; diese Version liest nur Format %d.", j->n[fm].num, API_SPIELSTAND_FORMAT);
    int pr = j_get(j, root, "preset");
    if (pr < 0 || j->n[pr].t != J_STR) return fail("spielstand", "Dem Spielstand fehlt „preset“.");
    c->preset = NULL;
    for (size_t i = 0; i < sizeof PRESETS / sizeof PRESETS[0]; i++)
        if (j_is(j, pr, PRESETS[i].name)) c->preset = &PRESETS[i];
    if (!c->preset) return fail("regeln", "Der Spielstand nutzt ein unbekanntes Regel-Preset. Diese Version kennt nur „25-jahre-hausregel“.");
    int cf = j_get(j, root, "config");
    if (cf < 0 || j->n[cf].t != J_OBJ) return fail("spielstand", "Dem Spielstand fehlt „config“.");
    const char *err = read_seats(j, cf, c);
    if (err) return err;
    if (!parse_seed(j, j_get(j, root, "seed"), &c->seed)) return fail("spielstand", "„seed“ im Spielstand fehlt oder ist ungültig.");
    *acts = j_get(j, root, "aktionen");
    if (*acts < 0 || j->n[*acts].t != J_ARR) return fail("spielstand", "Dem Spielstand fehlt die Liste „aktionen“.");
    int i = 0;
    for (int a = j->n[*acts].child; a >= 0; a = j->n[a].next, i++) {
        double v = j->n[a].num;
        if (j->n[a].t != J_NUM || v != (int)v || v < 0 || v >= NUM_ACTIONS)
            return fail("spielstand", "Aktion Nr. %d im Spielstand ist keine Aktionsnummer (0 bis %d).", i, NUM_ACTIONS - 1);
    }
    return NULL;
}

/* Baut die Partie aus dem Spielstand neu auf. Läuft g_game, ohne die vorige Partie zu kennen; NULL oder die Fehlerantwort. */
static const char *replay(const JParser *j, const GameCfg *c, int acts) {
    const char *err = start_game(c);
    if (err) return err;
    int i = 0;
    for (int a = j->n[acts].child; a >= 0; a = j->n[a].next, i++) {
        Action act = action_from_index((int)j->n[a].num);
        if (g_game.over || act.type == ACT_NONE || !round_is_legal(&g_game.sim.r, act))
            return fail("illegale_aktion", "Aktion Nr. %d (%d) im Spielstand ist an dieser Stelle nicht erlaubt%s.", i, (int)j->n[a].num,
                        g_game.over ? " (Partie schon beendet)" : "");
        if (!execute(act)) return fail("intern", "Interner Fehler beim Wiederholen von Aktion Nr. %d.", i);
    }
    return NULL;
}

const char *api_import(const char *stand_json_text) {
    job_cancel();   /* auch wenn der Import scheitert: Die Suche gehörte zu einem Zug, der danach nicht mehr ansteht */
    JParser j = {.p = stand_json_text ? stand_json_text : "", .cap = J_MAX_STAND};
    j.n = malloc(sizeof *j.n * (size_t)j.cap);
    if (!j.n) return fail("speicher", "Speicher voll");
    int root = j_value(&j, 0);
    j_ws(&j);
    GameCfg c;
    int acts = -1;
    const char *err = read_stand(&j, root, &c, &acts);
    if (!err) {
        /* Die laufende Partie bleibt beiseite, bis die neue vollständig steht: Bei einem Fehler gibt es keinen halben Zustand. */
        Game saved = g_game;
        memset(&g_game, 0, sizeof g_game);
        err = replay(&j, &c, acts);
        if (err) {
            game_free();
            g_game = saved;
        } else {
            game_release(&saved);
        }
    }
    free(j.n);
    if (err) return err;
    begin(true);
    int cur = to_move();
    b_printf(&g_out, ",\"amZug\":%d,\"menschAmZug\":%s,\"spielende\":%s,\"runde\":%d,\"aktionen\":%d", cur, cur == g_game.human ? "true" : "false",
             g_game.over ? "true" : "false", g_game.sim.r.round, g_game.act_n);
    return finish();
}

/* --- Zustands-Prüfsumme (Tests) --------------------------------------------------------------------------------------------- */

static void h_u64(Sha256 *s, uint64_t v) {
    uint8_t b[8];
    for (int i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (8 * i));
    sha256_update(s, b, 8);
}

static void h_cs(Sha256 *s, CardSet c) {
    h_u64(s, (uint64_t)c);
    h_u64(s, (uint64_t)(c >> 64));
}

static void h_bytes(Sha256 *s, const void *p, size_t n) {
    h_u64(s, n);
    if (n) sha256_update(s, p, n);
}

static void h_cfg(Sha256 *s, const RuleConfig *c) {
    uint8_t b[] = {c->players, c->special_mask, c->house_rule, c->dealer_may_pick_no_trump, c->cloud_suit_any, c->cloud_keeps_house_rule,
                   c->bomb_lead_binds_suit, c->cloud_before_juggler};
    sha256_update(s, b, sizeof b);
}

static void h_round(Sha256 *s, const RoundState *r) {
    for (int p = 0; p < MAX_PLAYERS; p++) h_cs(s, r->hands[p]);
    h_cs(s, r->stack);
    h_cs(s, r->played);
    h_cs(s, r->out);
    h_cfg(s, &r->cfg);
    uint8_t b[] = {r->round, r->dealer, r->phase, r->current, r->leader, r->trick_len, r->tricks_played, r->bomb_tricks, r->bids_made,
                   r->pass_count, r->werewolf_player, r->trump_card, (uint8_t)r->trump, (uint8_t)r->trick_suit, r->trick_free,
                   r->juggler_pending, r->cloud_pending};
    sha256_update(s, b, sizeof b);
    h_bytes(s, r->bids, sizeof r->bids);
    h_bytes(s, r->tricks_won, sizeof r->tricks_won);
    h_bytes(s, r->trick_card, sizeof r->trick_card);
    h_bytes(s, r->trick_var, sizeof r->trick_var);
    h_bytes(s, r->pass_pick, sizeof r->pass_pick);
}

static void h_info(Sha256 *s, const InfoState *is) {
    h_cfg(s, &is->cfg);
    uint8_t b[] = {is->me, is->round, is->dealer, is->phase, is->current, is->leader, is->trick_len, is->tricks_played, is->bomb_tricks,
                   is->bids_made, is->pass_count, is->werewolf_player, is->trump_card, is->stack_size, (uint8_t)is->trump,
                   (uint8_t)is->trick_suit, is->trick_free, is->juggler_pending, is->cloud_pending, is->pass_pick, is->given, is->received};
    sha256_update(s, b, sizeof b);
    h_bytes(s, is->bids, sizeof is->bids);
    h_bytes(s, is->tricks_won, sizeof is->tricks_won);
    h_bytes(s, is->trick_card, sizeof is->trick_card);
    h_bytes(s, is->trick_var, sizeof is->trick_var);
    h_cs(s, is->played);
    h_cs(s, is->out);
    for (int t = 0; t < MAX_ROUND_CARDS; t++) {
        const TrickRecord *tr = &is->tricks[t];
        h_bytes(s, tr->cards, sizeof tr->cards);
        h_bytes(s, tr->vars, sizeof tr->vars);
        uint8_t x[] = {tr->leader, tr->winner, tr->bombed};
        sha256_update(s, x, sizeof x);
    }
    h_cs(s, is->hand);
    h_bytes(s, is->void_suits, sizeof is->void_suits);
    for (int p = 0; p < MAX_PLAYERS; p++) h_cs(s, is->known[p]);
    h_cs(s, is->unknown);
}

void api_zustand_pruefsumme(char hex[65]) {
    const Game *g = &g_game;
    Sha256 s;
    sha256_init(&s);
    uint8_t head[] = {g->active, g->over, (uint8_t)g->players, (uint8_t)g->human, (uint8_t)(g->preset ? g->preset - PRESETS : 0xFF)};
    sha256_update(&s, head, sizeof head);
    h_u64(&s, g->seed);
    for (int p = 0; p < MAX_PLAYERS; p++) {
        char label[96] = "";
        if (p < g->players && p != g->human) bot_label(&g->bots[p].bot, label, sizeof label);
        h_bytes(&s, g->level[p], strlen(g->level[p]));
        h_bytes(&s, label, strlen(label));
    }
    /* Simulator: Spielstand, Wahrheit der Runde, InfoState jedes Platzes */
    const Sim *sim = &g->sim;
    h_cfg(&s, &sim->g.cfg);
    uint8_t gs[] = {sim->g.rounds_total, sim->g.round_index, sim->g.dealer, (uint8_t)sim->tracked, sim->in_round};
    sha256_update(&s, gs, sizeof gs);
    for (int p = 0; p < MAX_PLAYERS; p++) h_u64(&s, (uint64_t)(int64_t)sim->g.points[p]);
    h_u64(&s, sim->deal_seed);
    h_round(&s, &sim->r);
    for (int p = 0; p < MAX_PLAYERS; p++) h_info(&s, &sim->info[p]);
    /* Aktionsliste und Ereignisse (die Oberfläche liest sie mit api_events_since) */
    h_bytes(&s, g->acts, (size_t)g->act_n);
    h_u64(&s, (uint64_t)g->ev_n);
    h_bytes(&s, g->ev_off, sizeof *g->ev_off * (size_t)g->ev_n);
    h_bytes(&s, g->events.s, g->events.len);
    uint8_t d[32];
    sha256_final(&s, d);
    sha256_hex(d, hex);
}
