/* Modell für die Bots: geladenes Netz + Aufruf auf einem InfoState.
 *
 * Ein `NetModel` ist nach dem Laden unveränderlich und wird je Pfad (und Dateistand) einmal geladen und für die Dauer des
 * Programms behalten; `netmodel_get` darf aus mehreren Threads gerufen werden. Jede Anfrage bekommt einen eigenen
 * Inferenz-Klon (gemeinsame Gewichte, eigene Puffer), deshalb dürfen beliebig viele Threads (Suche, Bot-Vergleiche) dasselbe
 * Modell gleichzeitig befragen. */
#ifndef WIZARD_BOTS_NETMODEL_H
#define WIZARD_BOTS_NETMODEL_H

#include <stdbool.h>
#include <stddef.h>

#include "core/infostate.h"
#include "nn/net.h"

typedef struct NetModel {
    Net *net;
    char path[256];
    char arch[80];      /* z. B. „512-512-256“ (nur der Rumpf) */
    char label[80];    /* „Netz Gen 1 (512-512-256)“ */
    unsigned generation;
} NetModel;

/* Lädt das Modell (oder holt es aus dem Zwischenspeicher). NULL mit klarer Meldung in `err`, wenn die Datei fehlt, keine
 * Modelldatei ist, beschädigt ist oder nicht zu dieser Programmversion passt (Merkmalsversion, Architektur). */
const NetModel *netmodel_get(const char *path, char *err, size_t cap);

/* Lädt ein Modell aus dem Inhalt einer Modelldatei (gleiche Prüfungen wie netmodel_get), ohne Zwischenspeicher: Es gehört dem
 * Aufrufer (netmodel_free). `name` erscheint in Meldungen. */
NetModel *netmodel_from_mem(const void *data, size_t len, const char *name, char *err, size_t cap);
void netmodel_free(NetModel *m);

/* Modell-Index: `models/AKTUELL` ist eine Textdatei mit dem Dateinamen (relativ zum Modell-Ordner) des Standardmodells.
 * Der Ordner ist `models`, überschreibbar mit der Umgebungsvariablen WIZARD_MODELLE (Tests). `netz` ohne Modell, `prior=aktuell`
 * und der Standard-Prior im Tisch-/Solo-Modus laden dieses Modell. */
const char *netmodel_dir(void);
/* Pfad des aktuellen Modells (Ordner + Name aus AKTUELL). false mit Meldung, wenn AKTUELL fehlt, leer ist oder auf keine Datei zeigt. */
bool netmodel_current_path(char *path, size_t cap, char *err, size_t errcap);
/* Schreibt AKTUELL atomar (`name` = reiner Dateiname im Modell-Ordner, endet auf .wznn, Datei muss ein ladbares Modell sein). */
bool netmodel_set_current(const char *name, char *err, size_t errcap);
/* Lädt das aktuelle Modell (netmodel_current_path + netmodel_get). */
const NetModel *netmodel_get_current(char *err, size_t cap);

/* Policy über die legalen Aktionen des Betrachters: `legal[0..n)` (aus infostate_legal_own_actions), `p[i]` = Wahrscheinlichkeit
 * (Summe 1) der Aktion legal[i]; `value` (optional) = erwartete Rundenpunkte laut Value-Kopf. Ein Vorwärtslauf, ein Klon je Aufruf.
 * In der Jongleur-Weitergabe zählt die Reihenfolge nicht (der Aufrufer muss `current` nicht setzen). false bei Speichermangel
 * oder wenn der Betrachter nicht am Zug ist (n == 0). */
bool netmodel_policy(const NetModel *m, const InfoState *is, const Action *legal, int n, float *p, float *value);

#endif
