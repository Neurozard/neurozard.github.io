/* Ereignis-Log außerhalb des heißen Zustands: sammelt die RoundEvents einer Runde
 * in einem Array fester Größe (kein malloc). Für Logs, Replay und später Netz-Merkmale. */
#ifndef WIZARD_CORE_EVENTLOG_H
#define WIZARD_CORE_EVENTLOG_H

#include "core/round.h"

enum { EVENTLOG_MAX = 160 }; /* ≥ 6 Ansagen + 2 Wahlen + 60 Karten + 6 Weitergaben + 1 Wolke, mit Reserve */

typedef struct {
    int n;
    bool overflow; /* es gab mehr Ereignisse als EVENTLOG_MAX (wird nicht erreicht) */
    RoundEvent ev[EVENTLOG_MAX];
} EventLog;

static inline void eventlog_clear(EventLog *l) { l->n = 0; l->overflow = false; }

/* round_apply und Ereignis mitschreiben. */
static inline void eventlog_apply(EventLog *l, RoundState *s, Action a) {
    RoundEvent e;
    round_apply_ev(s, a, &e);
    if (l->n < EVENTLOG_MAX) l->ev[l->n++] = e;
    else l->overflow = true;
}

#endif
