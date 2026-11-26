/* Kleine Netz-Bibliothek: Rumpf aus Dense+ReLU-Schichten, drei lineare Köpfe.
 *
 *   Eingabe (FEATURE_DIM) → h[0] → … → h[n−1]   (ReLU)
 *     Policy-Kopf   NUM_ACTIONS Logits (169; Softmax nur über die legalen Aktionen)
 *     Value-Kopf    1 Wert = erwartete Rundenpunkte / NET_VALUE_SCALE
 *     Stichzahl-Kopf 21 Logits: Verteilung der eigenen Stichzahl der Runde (0–20)
 *
 * Alle Parameter liegen in einem zusammenhängenden float32-Array (Gradienten und Adam-Momente daneben). Arbeitsspeicher
 * für Aktivierungen wird einmal mit `net_reserve` angelegt; Vorwärtspfad und Training allokieren nicht. Alle Schleifen
 * sind über OpenMP parallel und ergeben mit den eigenen Matrixkernen für jede Threadzahl dasselbe Ergebnis. */
#ifndef WIZARD_NN_NET_H
#define WIZARD_NN_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/action.h"

enum {
    NET_MAX_HIDDEN = 8,
    NET_POLICY = NUM_ACTIONS,   /* 169 */
    NET_AUX = 21,               /* Stichzahl 0–20 */
    NET_FORMAT_VERSION = 1,
    NET_KIND_POLICY = 0,        /* Rumpf + Policy-/Value-/Stichzahl-Kopf (Eingabe: InfoState-Merkmale) */
    NET_KIND_WERT = 1,          /* Wertnetz: Rumpf + Value-/Stichzahl-Kopf, KEIN Policy-Kopf (Eingabe: Vollinfo-Merkmale) */
};
#define NET_VALUE_SCALE 20.0f   /* Punkte je Einheit des Value-Kopfs */

typedef struct {
    int in_dim;
    int nh;
    int h[NET_MAX_HIDDEN];
    int kind;                   /* NET_KIND_*; 0 = Policy-Netz (alle älteren Modelle) */
} NetArch;

/* Metadaten der Modelldatei. */
typedef struct {
    uint32_t generation;
    int64_t created;            /* Unix-Zeit */
    uint64_t train_examples;    /* so viele Beispiele hat das Netz gesehen (inkl. Wiederholungen) */
    float val_loss, val_policy, val_value, val_aux;   /* Validierung der letzten Epoche (NaN = unbekannt) */
    uint32_t epochs_done;
    uint64_t step;              /* Optimierungsschritte (für Adam) */
    char note[96];
} NetMeta;

typedef struct {
    int in, out;
    size_t woff, boff;
} NetLayer;

typedef struct Net {
    NetArch arch;
    int nlayers;                /* nh Rumpfschichten + 3 Köpfe */
    NetLayer layer[NET_MAX_HIDDEN + 3];
    size_t nparams;
    float *params, *grads, *m, *v;   /* Gewichte, Gradienten, Adam-Momente */
    NetMeta meta;
    bool params_shared;         /* Inferenz-Klon: `params` gehört einem anderen Netz (nur lesen, nicht freigeben) */
    /* Arbeitsspeicher */
    int cap;                    /* größte Batchgröße */
    const float *x;             /* Eingabe des letzten Vorwärtslaufs (nicht kopiert) */
    float *act[NET_MAX_HIDDEN]; /* Aktivierungen nach ReLU, cap × h[l] */
    float *logits;              /* cap × NET_POLICY */
    float *probs;               /* cap × NET_POLICY: maskierte Softmax (nach net_loss/net_infer) */
    float *value;               /* cap */
    float *aux;                 /* cap × NET_AUX (Logits) */
    float *auxp;                /* cap × NET_AUX (Softmax) */
    float *g[2];                /* Gradient am Rumpf (Ping-Pong), cap × max(h) */
    float *dlog, *dval, *daux;  /* Gradienten an den Köpfen */
    double *rowloss;            /* 3 × cap */
} Net;

/* Startgröße laut Plan. */
NetArch net_arch_default(int in_dim);
/* Liest „512,512,256“ (1 bis NET_MAX_HIDDEN Größen); false bei Fehler. */
bool net_arch_parse(NetArch *a, int in_dim, const char *text);
/* Wertnetz-Architektur: wie net_arch_parse, setzt aber kind = NET_KIND_WERT. */
bool net_arch_parse_wert(NetArch *a, int in_dim, const char *text);
void net_arch_format(const NetArch *a, char *buf, size_t cap);

/* Erzeugt ein Netz mit He-Initialisierung (Rumpf) bzw. kleiner Initialisierung (Köpfe). NULL bei ungültiger Architektur. */
Net *net_create(const NetArch *arch, uint64_t seed);
void net_free(Net *n);
/* Inferenz-Klon: teilt die (nur gelesenen) Gewichte von `src`, hat aber eigene Arbeitspuffer für Batches bis `batch`
 * Zeilen. Dadurch dürfen mehrere Threads dasselbe Modell gleichzeitig befragen (jeder mit seinem Klon). `src` muss den
 * Klon überleben. NULL bei Speichermangel. */
Net *net_clone_infer(const Net *src, int batch);
/* Legt Arbeitsspeicher für Batches bis `batch` Zeilen an (vergrößert bei Bedarf). false bei Speichermangel. */
bool net_reserve(Net *n, int batch);
/* Anzahl der Parameter, Multiplikationen je Beispiel (Vorwärts). */
size_t net_param_count(const NetArch *a);
double net_flops_forward(const NetArch *a);   /* Gleitkommaoperationen je Beispiel, vorwärts */

/* Vorwärtslauf für B Zeilen (x: B × in_dim). Danach stehen logits, value, aux im Netz. B ≤ cap. */
void net_forward(Net *n, const float *x, int B);

/* Wie net_forward, aber die erste Schicht summiert nur die Zeilen der Eingänge ungleich 0 (die Vollinfo-Merkmale sind zu ≈ 88 % 0):
 * für Inferenz mit dünner Eingabe. Rundet anders als net_forward (andere Summationsreihenfolge), ist aber selbst für jede Batchgröße
 * und Threadzahl bitgleich (jede Zeile für sich). */
void net_forward_sparse(Net *n, const float *x, int B);

/* Inferenz: Vorwärtslauf + maskierte Softmax. mask: B × NUM_ACTIONS (1 = legal). probs/value dürfen NULL sein. */
void net_infer(Net *n, const float *x, const uint8_t *mask, int B, float *probs, float *value);

/* --- Verlust und Gradient ------------------------------------------------------------------------------------- */

typedef struct {
    const float *x;             /* B × in_dim */
    const uint8_t *mask;        /* B × NUM_ACTIONS */
    const float *policy;        /* B × NUM_ACTIONS: Zielverteilung (über die legalen Aktionen, Summe 1) */
    const float *value;         /* B: Ziel in Punkten (wird durch NET_VALUE_SCALE geteilt) */
    const int8_t *tricks;       /* B: Stichzahl 0–20, −1 = unbekannt */
    int B;
    float w_policy, w_value, w_aux;
} NetBatch;

typedef struct {
    double policy, value, aux;  /* mittlerer Verlust je Beispiel, ungewichtet (policy: je Zeile mit ≥ 2 legalen Aktionen) */
    double total;               /* gewichtete Summe */
    long rows, policy_rows, aux_rows, top1;   /* Top-1: argmax der Policy = argmax des Ziels */
    double value_sq_pts;        /* Summe (Value − Ziel)² in Punkten² (für RMSE in Punkten) */
} NetLoss;

/* Vorwärtslauf, Verlust und (backward = true) Gradienten in net->grads. */
void net_loss(Net *n, const NetBatch *b, bool backward, NetLoss *out);

typedef struct {
    float lr, beta1, beta2, eps, weight_decay;
    float clip_norm;            /* 0 = kein Clipping */
} NetOptim;
NetOptim net_optim_default(void);
/* Ein AdamW-Schritt aus net->grads. Gibt die Norm des Gradienten (vor dem Clipping) zurück. */
double net_adamw_step(Net *n, const NetOptim *o);

/* --- Modelldatei (.wznn) --------------------------------------------------------------------------------------- */

/* Schreibt atomar (.tmp, dann umbenennen). with_opt = true hängt Adam-Momente an (Checkpoint). */
bool net_save(const Net *n, const char *path, bool with_opt, char *err, size_t cap);
/* Lädt ein POLICY-Modell oder einen Checkpoint (ein Wertnetz wird mit klarer Meldung abgelehnt, Typ in der Modelldatei). Lehnt ab: falsche Magic, Formatversion, Merkmalsversion/-länge, ungültige Architektur,
 * Prüfsumme, abgeschnittene Datei. `with_opt_out` (optional) meldet, ob Momente geladen wurden. */
Net *net_load(const char *path, bool *with_opt_out, char *err, size_t cap);
/* Wie net_load, aber für ein Wertnetz (NET_KIND_WERT); ein Policy-Modell wird mit klarer Meldung abgelehnt. */
Net *net_load_wert(const char *path, bool *with_opt_out, char *err, size_t cap);
/* Wie net_load bzw. net_load_wert, aber aus dem Inhalt einer Modelldatei im Speicher (Browser: kein Dateisystem). */
Net *net_load_mem(const void *data, size_t len, bool *with_opt_out, char *err, size_t cap);
Net *net_load_wert_mem(const void *data, size_t len, bool *with_opt_out, char *err, size_t cap);
/* Nur die Kopfdaten lesen (Architektur, Metadaten). */
bool net_peek(const char *path, NetArch *arch, NetMeta *meta, char *err, size_t cap);

#endif
