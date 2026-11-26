/* Wertnetz für die Suche: bewertet einen vollständigen RoundState (alle Hände bekannt) aus Sicht
 * eines Spielers: erwartete Rundenpunkte am Rundenende und Verteilung seiner Stichzahl.
 *
 * Laden und Zwischenspeicher wie bei `netmodel` (je Pfad und Dateistand einmal, thread-sicher). Ausgewertet wird mit einem
 * Arbeitsbereich je Thread (`WertWork`: Inferenz-Klon + Merkmalspuffer, vom Aufrufer angelegt) und der dünnen ersten Schicht (`net_forward_sparse`): Jede Zeile wird für
 * sich gerechnet, das Ergebnis hängt weder von der Batchgröße noch von der Threadzahl ab.
 *
 * Modell-Index: `models/AKTUELL-WERT` (Dateiname) ist das Standard-Wertnetz (`wert=aktuell`, Standard von `such` im Solo-Modus). */
#ifndef WIZARD_BOTS_WERTMODEL_H
#define WIZARD_BOTS_WERTMODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/round.h"
#include "nn/net.h"

typedef struct WertModel {
    Net *net;
    char path[256];
    char name[80];     /* Dateiname ohne Endung, z. B. „wert001“ */
    char arch[80];     /* Rumpf, z. B. „256-128“ */
    unsigned generation;
} WertModel;

const WertModel *wertmodel_get(const char *path, char *err, size_t cap);
/* Wie netmodel_from_mem: aus dem Speicher, ohne Zwischenspeicher, gehört dem Aufrufer (wertmodel_free). */
WertModel *wertmodel_from_mem(const void *data, size_t len, const char *name, char *err, size_t cap);
void wertmodel_free(WertModel *m);

bool wertmodel_current_path(char *path, size_t cap, char *err, size_t errcap);
bool wertmodel_set_current(const char *name, char *err, size_t errcap);
const WertModel *wertmodel_get_current(char *err, size_t cap);

enum { WERT_BATCH = 64 };

typedef struct WertWork WertWork;
/* Arbeitsbereich für einen Thread (NULL bei Speichermangel). */
WertWork *wertmodel_work_new(const WertModel *m);
void wertmodel_work_free(WertWork *w);

/* Bewertet n Zustände: s[i] aus Sicht von persp[i]. points[i] = erwartete Rundenpunkte; tricks (optional, n × NET_AUX) = Verteilung
 * der Stichzahl. Gerechnet wird in Stücken zu WERT_BATCH. false bei Speichermangel. */
bool wertmodel_eval(WertWork *w, const RoundState *const *s, const uint8_t *persp, int n, float *points, float *tricks);

#endif
