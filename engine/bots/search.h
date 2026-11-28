/* Such-Engine: Perfect Information Monte Carlo (PIMC) über alle acht Entscheidungsarten.
 *
 * Aus dem InfoState des Spielers werden N Welten gezogen (`sampler`). In jeder Welt wird jede legale Aktion ausgeführt
 * und die Runde mit der Rollout-Politik (die Heuristik mit perfekter Information innerhalb der Welt, direkt auf dem
 * RoundState, ohne InfoState) zu Ende gespielt. Alle Aktionen werden in denselben Welten und mit denselben Rollout-Seeds
 * bewertet (Common Random Numbers). Gewählt wird die Aktion mit dem höchsten Mittelwert der Zielfunktion.
 *
 * Ansagen laufen genauso: Die Ansage b wird in der Welt gesetzt, danach spielen alle (auch der Betrachter) die
 * Rollout-Politik zu Ende; Gegner nach mir sagen per Heuristik an. Aus denselben Rollouts entsteht die Verteilung der
 * eigenen Stichzahl je Ansage.
 *
 * Determinismus: Welt i bekommt einen eigenen Generator aus (Basisseed, i); die Ergebnisse werden in Weltreihenfolge
 * summiert. Mit fester Weltzahl (`samples`) ist die Entscheidung damit unabhängig von der Threadzahl. Mit Zeitbudget
 * hängt die Zahl der Welten von der Rechengeschwindigkeit ab. */
#ifndef WIZARD_BOTS_SEARCH_H
#define WIZARD_BOTS_SEARCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bots/sampler.h"
#include "core/infostate.h"

struct NetModel;   /* bots/netmodel.h */
struct WertModel;  /* bots/wertmodel.h */

typedef enum {
    SEARCH_OWN = 0,       /* eigene Rundenpunkte */
    SEARCH_RELATIVE = 1,  /* eigene Rundenpunkte minus Durchschnitt der Gegner */
} SearchObjective;

enum { SEARCH_PHASE_BID = 1, SEARCH_PHASE_PLAY = 2, SEARCH_PHASE_ALL = 3 };

/* Policy-Prior: Ein Netz-Aufruf auf dem InfoState je Entscheidung liefert eine Wahrscheinlichkeit je
 * legaler Aktion; die Suche rechnet nur die besten Kandidaten durch (Kandidaten kürzen). */
enum { SEARCH_PRIOR_ALL = MAX_LEGAL_ACTIONS };

/* Wertnetz: Nach der Aktion spielt die Heuristik bis zum nächsten Stichbeginn (bei Ansagen: bis zum Ende
 * der Ansage-Phase) und `wert_k` weitere Stiche; dann bewertet das Wertnetz den erreichten Zustand (statt bis zum Rundenende zu
 * spielen). Endet die Runde vorher oder sind dann weniger als `wert_rest` Stiche übrig, wird normal zu Ende gespielt.
 * wert_k = SEARCH_WERT_ENDE: immer bis zum Rundenende (= ohne Wertnetz, bitgleich). */
enum { SEARCH_WERT_ENDE = 99 };

typedef struct {
    int samples;          /* Welten je Entscheidung; 0 = Zeitbudget */
    double time_ms;       /* Zeitbudget je Entscheidung in ms (nur bei samples == 0) */
    int min_samples;      /* Zeitbudget: mindestens so viele Welten */
    int max_samples;      /* Zeitbudget: höchstens so viele Welten */
    int hurry_samples;    /* Zeitbudget: nach search_hurry mindestens so viele Welten (und mindestens min_samples) */
    int objective;        /* SearchObjective */
    bool weight_bids;     /* Ansage-Gewichtung der Welten (Resampling) */
    int weight_pool;      /* Kandidaten je Resampling */
    double weight_sigma;  /* Streuung der Ansage um die Schätzung, in Stichen */
    double rollout_eps;   /* Wahrscheinlichkeit eines Zufallszugs in den Rollouts (0 = Heuristik pur) */
    bool realistic_bids;  /* Rollout: alle bieten wie der echte Heuristik-Bot (aus eigener Sicht) statt mit perfekter Information (Standard an) */
    double prior_bonus;   /* Bonus in Punkten für die Aktion der Rollout-Politik (Gleichstände zugunsten der Heuristik) */
    double race_z;        /* Racing: Aktionen, die gepaart um mehr als race_z Standardfehler hinter der besten liegen,
                             scheiden aus (0 = aus) */
    int race_min;         /* Racing frühestens nach so vielen Welten */
    const struct NetModel *prior_model;  /* Policy-Prior (NULL = ohne); das Modell gehört dem Zwischenspeicher von netmodel_get */
    int prior_k;          /* mindestens so viele Aktionen (Standard 4; SEARCH_PRIOR_ALL = alle = wie ohne Prior) */
    double prior_mass;    /* und mindestens so viele, dass ihre Prior-Masse diese Schwelle erreicht (Standard 0,9) */
    const struct WertModel *wert_model;  /* Wertnetz (NULL = ohne); gehört dem Zwischenspeicher von wertmodel_get */
    int wert_k;           /* Stiche Heuristik nach dem nächsten Stichbeginn, dann Wertnetz (SEARCH_WERT_ENDE = nie) */
    int wert_rest;        /* Wertnetz nur, wenn dann noch mindestens so viele Stiche zu spielen sind */
    int wert_phases;      /* SEARCH_PHASE_*: in welchen Entscheidungen das Wertnetz wirkt (ANSAGE = Ansage und Trumpfwahl, SPIEL = der Rest; Standard SPIEL) */
    int phases;           /* nur für den Bot `such`: welche Entscheidungen die Suche trifft (SEARCH_PHASE_*), der Rest die Heuristik */
    bool paired;          /* gepaarten Abstand (gap, gap_se) zur besten Aktion berechnen */
    int threads;          /* 0 = alle */
    uint64_t seed;        /* Basisseed der Welten */
} SearchParams;

SearchParams search_params_default(void);
/* Standard-Prior: lädt das Modell aus models/AKTUELL (netmodel_get_current) und setzt k und Masse. Gibt es kein Modell (oder ist es
 * unbrauchbar), bleibt `p` unverändert (= Suche ohne Prior). */
void search_params_default_prior(SearchParams *p, int k, double mass);
/* Standard-Wertnetz: lädt models/AKTUELL-WERT (wertmodel_get_current); ohne Wertnetz bleibt `p` unverändert. */
void search_params_default_wert(SearchParams *p);
/* Prior: „prior=models/x.wznn“ (Modellpfad; „aktuell“ = Modell aus models/AKTUELL, „aus“ = kein Prior; eine Zahl ist ein Bonus in Punkten für die
 * Heuristik-Aktion), „k=4|alle“, „masse=0.9“.
 * Wertnetz: „wert=models/w.wznn|aktuell|aus“, „wert_k=1|ende“ (Standard 1), „wert_rest=3“ (Standard 3), „wert_phase=spiel|alle|ansage“ (Standard spiel).
 * „eile=150“: Untergrenze an Welten nach search_hurry.
 * „samples=400,ziel=eigen,zeit=500ms,gewicht=an,eps=0.05,threads=1,seed=7,pool=4,sigma=1.2,prior=0.5,race=3,phase=ansage|spiel|alle,gebote=real|orakel“ (Schlüssel durch
 * Komma oder Leerzeichen getrennt) auf `p` anwenden. `zeit` setzt samples = 0. false mit Meldung in `err`. */
bool search_params_apply(SearchParams *p, const char *spec, char *err, size_t cap);
/* Zeitangabe „500ms“, „1.5s“, „2“ (= ms) in Millisekunden. */
bool search_parse_time_ms(const char *text, double *ms);
/* Kurzbeschreibung für die Anzeige, z. B. „PIMC 400 Welten“, „PIMC 1,5 s“. */
size_t search_describe(const SearchParams *p, char *buf, size_t cap);

typedef struct {
    Action action;
    double mean;          /* Mittel der Zielfunktion (Punkte) */
    double se;            /* Standardfehler des Mittels */
    int worlds;           /* Welten, in denen die Aktion bewertet wurde */
    double gap, gap_se;   /* nur mit `paired`: Mittel (beste − diese Aktion) über die gemeinsamen Welten und sein Standardfehler */
    float tricks[MAX_ROUND_CARDS + 1];  /* nur bei Ansagen: P(eigene Stichzahl = k) wenn diese Ansage gespielt wird */
} SearchActionStat;

typedef struct {
    int n;                /* Zahl der legalen Aktionen */
    SearchActionStat act[MAX_LEGAL_ACTIONS];  /* in der Reihenfolge der legalen Aktionen (nach Index) */
    int best;             /* Index in act */
    int rank[MAX_LEGAL_ACTIONS];  /* Aktionen nach Mittelwert absteigend (Indizes in act) */
    bool has_tricks;      /* Ansage: `tricks` gefüllt */
    bool trivial;         /* nur eine legale Aktion: ohne Suche entschieden */
    int worlds;           /* gezogene (gültige) Welten */
    double seconds;       /* verbrauchte Rechenzeit */
    SamplerStats sampler;
    bool has_prior;       /* der Prior hat mitgewirkt */
    float prior_p[MAX_LEGAL_ACTIONS];  /* Prior-Wahrscheinlichkeit je Aktion (nur mit has_prior) */
    double prior_seconds; /* Zeit des Netz-Aufrufs (in `seconds` enthalten) */
    int excluded;         /* PRUNE: Zahl der gar nicht durchgerechneten Aktionen (worlds == 0) */
    const struct NetModel *prior_used;   /* Prior-Modell, wenn es mitgewirkt hat (für die Anzeige) */
    const struct WertModel *wert_used;   /* Wertnetz, wenn es eingesetzt war (wert_k < ende) */
} SearchResult;

/* Entscheidet für den Betrachter des InfoState (muss am Zug sein; in der Jongleur-Weitergabe zählt die Reihenfolge der
 * Gegner nicht). false, wenn keine Entscheidung offen ist. `res` darf nicht NULL sein. */
bool search_decide(const SearchParams *p, const InfoState *is, SearchResult *res);

/* Suche in Scheiben (Browser: zwischen zwei Scheiben nimmt der Worker Nachrichten an).
 *
 *   SearchJob *j = search_begin(&p, is);         NULL, wenn keine Entscheidung offen ist (oder kein Speicher)
 *   while (!search_step(j, 25)) { … }            rechnet ganze Bündel von Welten, bis die Scheibe (ms) um ist; true = fertig
 *   search_hurry(j);                             „beeilen“: aufhören, sobald search_hurry_min Welten gerechnet sind
 *   search_end(j, &res);                         Ergebnis wie search_decide; gibt j frei (search_cancel: ohne Ergebnis)
 *
 * Eine Scheibe endet nur zwischen zwei Bündeln; Bündelgröße, Reihenfolge der Welten und Racing sind dieselben wie ohne Scheiben.
 * Mit fester Weltzahl ist das Ergebnis deshalb bitgleich mit search_decide, egal wie lang die Scheiben sind; search_hurry wirkt
 * dort nicht. search_begin kopiert `p` und den InfoState. */
typedef struct SearchJob SearchJob;
SearchJob *search_begin(const SearchParams *p, const InfoState *is);
bool search_step(SearchJob *j, double slice_ms);   /* slice_ms <= 0: bis zum Ende */
void search_hurry(SearchJob *j);
int search_job_worlds(const SearchJob *j);         /* bisher gezogene Welten */
int search_hurry_min(const SearchParams *p);
bool search_end(SearchJob *j, SearchResult *res);
void search_cancel(SearchJob *j);

/* Wert einer bestimmten (legalen) Aktion in einer fertigen Suche; −1, wenn sie nicht vorkommt. */
int search_find(const SearchResult *res, Action a);

#endif
