#define _POSIX_C_SOURCE 200809L
#include "bots/wertmodel.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "bots/netmodel.h"   /* netmodel_dir */
#include "features/features.h"

enum { CACHE_MAX = 32 };

typedef struct {
    char path[256];
    long long size, mtime;
    WertModel *m;
} Entry;

static Entry g_cache[CACHE_MAX];
static int g_cache_n;

static WertModel *model_wrap(Net *n, const char *path) {
    WertModel *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->net = n;
    snprintf(m->path, sizeof m->path, "%s", path);
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    snprintf(m->name, sizeof m->name, "%.79s", b);
    char *dot = strrchr(m->name, '.');
    if (dot && strcmp(dot, ".wznn") == 0) *dot = 0;
    size_t pos = 0;
    for (int i = 0; i < n->arch.nh && pos + 8 < sizeof m->arch; i++)
        pos += (size_t)snprintf(m->arch + pos, sizeof m->arch - pos, "%s%d", i ? "-" : "", n->arch.h[i]);
    m->generation = n->meta.generation;
    return m;
}

WertModel *wertmodel_from_mem(const void *data, size_t len, const char *name, char *err, size_t cap) {
    char e[240];
    Net *n = net_load_wert_mem(data, len, NULL, e, sizeof e);
    if (!n) { snprintf(err, cap, "Wertnetz „%s“ lässt sich nicht laden: %s", name, e); return NULL; }
    if (n->arch.in_dim != FULL_FEATURE_DIM) {
        snprintf(err, cap, "Wertnetz „%s“ erwartet %d Eingaben, dieses Programm kodiert %d Vollinfo-Merkmale.", name, n->arch.in_dim, FULL_FEATURE_DIM);
        net_free(n);
        return NULL;
    }
    WertModel *m = model_wrap(n, name);
    if (!m) { net_free(n); snprintf(err, cap, "Speicher voll"); }
    return m;
}

void wertmodel_free(WertModel *m) {
    if (!m) return;
    net_free(m->net);
    free(m);
}

const WertModel *wertmodel_get(const char *path, char *err, size_t cap) {
    if (!path || !*path) { snprintf(err, cap, "Kein Wertnetz angegeben (z. B. wert=models/wert001.wznn)."); return NULL; }
    if (strlen(path) >= sizeof g_cache[0].path) { snprintf(err, cap, "Modellpfad zu lang."); return NULL; }
    struct stat sb;
    if (stat(path, &sb) != 0) { snprintf(err, cap, "Wertnetz „%s“ nicht gefunden.", path); return NULL; }
    if (!S_ISREG(sb.st_mode)) { snprintf(err, cap, "Wertnetz „%s“ ist keine Datei.", path); return NULL; }
    const WertModel *result = NULL;
    char msg[300] = "";
#pragma omp critical(wizard_wertmodel_cache)
    {
        for (int i = 0; i < g_cache_n && !result; i++)
            if (strcmp(g_cache[i].path, path) == 0 && g_cache[i].size == (long long)sb.st_size && g_cache[i].mtime == (long long)sb.st_mtime)
                result = g_cache[i].m;
        if (!result) {
            char e[240];
            Net *n = net_load_wert(path, NULL, e, sizeof e);
            if (!n) {
                snprintf(msg, sizeof msg, "Wertnetz „%s“ lässt sich nicht laden: %s", path, e);
            } else if (n->arch.in_dim != FULL_FEATURE_DIM) {
                snprintf(msg, sizeof msg, "Wertnetz „%s“ erwartet %d Eingaben, dieses Programm kodiert %d Vollinfo-Merkmale.", path, n->arch.in_dim, FULL_FEATURE_DIM);
                net_free(n);
            } else if (g_cache_n >= CACHE_MAX) {
                net_free(n);
                snprintf(msg, sizeof msg, "Zu viele verschiedene Wertnetze geladen.");
            } else {
                WertModel *m = model_wrap(n, path);
                if (!m) {
                    net_free(n);
                    snprintf(msg, sizeof msg, "Speicher voll");
                } else {
                    Entry *en = &g_cache[g_cache_n++];
                    snprintf(en->path, sizeof en->path, "%s", path);
                    en->size = (long long)sb.st_size;
                    en->mtime = (long long)sb.st_mtime;
                    en->m = m;
                    result = m;
                }
            }
        }
    }
    if (!result) snprintf(err, cap, "%s", msg);
    return result;
}

bool wertmodel_current_path(char *path, size_t cap, char *err, size_t errcap) {
    char idx[300];
    snprintf(idx, sizeof idx, "%s/AKTUELL-WERT", netmodel_dir());
    FILE *f = fopen(idx, "r");
    if (!f) { snprintf(err, errcap, "Kein Standard-Wertnetz: „%s“ fehlt.", idx); return false; }
    char name[200] = "";
    if (!fgets(name, sizeof name, f)) name[0] = 0;
    fclose(f);
    size_t n = strlen(name);
    while (n && (name[n - 1] == '\n' || name[n - 1] == '\r' || name[n - 1] == ' ' || name[n - 1] == '\t')) name[--n] = 0;
    if (!n || strchr(name, '/')) { snprintf(err, errcap, "„%s“ muss einen reinen Dateinamen enthalten (z. B. wert001.wznn).", idx); return false; }
    int w = snprintf(path, cap, "%s/%s", netmodel_dir(), name);
    if (w < 0 || (size_t)w >= cap) { snprintf(err, errcap, "Modellpfad zu lang."); return false; }
    struct stat sb;
    if (stat(path, &sb) != 0 || !S_ISREG(sb.st_mode)) { snprintf(err, errcap, "Das Standard-Wertnetz „%s“ (laut %s) gibt es nicht.", path, idx); return false; }
    return true;
}

const WertModel *wertmodel_get_current(char *err, size_t cap) {
    char path[300];
    if (!wertmodel_current_path(path, sizeof path, err, cap)) return NULL;
    return wertmodel_get(path, err, cap);
}

bool wertmodel_set_current(const char *name, char *err, size_t errcap) {
    size_t n = name ? strlen(name) : 0;
    if (!n || strchr(name, '/') || n < 6 || strcmp(name + n - 5, ".wznn") != 0) {
        snprintf(err, errcap, "Erwartet wird ein Dateiname im Ordner %s mit Endung .wznn (ohne Pfad).", netmodel_dir());
        return false;
    }
    char path[300], e[300];
    snprintf(path, sizeof path, "%s/%s", netmodel_dir(), name);
    if (!wertmodel_get(path, e, sizeof e)) { snprintf(err, errcap, "%s", e); return false; }
    char idx[300], tmp[320];
    snprintf(idx, sizeof idx, "%s/AKTUELL-WERT", netmodel_dir());
    snprintf(tmp, sizeof tmp, "%s.tmp", idx);
    FILE *f = fopen(tmp, "w");
    if (!f) { snprintf(err, errcap, "„%s“ lässt sich nicht schreiben.", tmp); return false; }
    bool ok = fprintf(f, "%s\n", name) > 0;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, idx) != 0) { remove(tmp); snprintf(err, errcap, "„%s“ lässt sich nicht schreiben.", idx); return false; }
    return true;
}

struct WertWork {
    Net *clone;
    float *x;
};

WertWork *wertmodel_work_new(const WertModel *m) {
    WertWork *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->clone = net_clone_infer(m->net, WERT_BATCH);
    w->x = malloc(sizeof(float) * WERT_BATCH * FULL_FEATURE_DIM);
    if (!w->clone || !w->x) { wertmodel_work_free(w); return NULL; }
    return w;
}

void wertmodel_work_free(WertWork *w) {
    if (!w) return;
    net_free(w->clone);
    free(w->x);
    free(w);
}

bool wertmodel_eval(WertWork *w, const RoundState *const *s, const uint8_t *persp, int n, float *points, float *tricks) {
    if (!w) return false;
    Net *c = w->clone;
    for (int a = 0; a < n; a += WERT_BATCH) {
        int B = n - a < WERT_BATCH ? n - a : WERT_BATCH;
        for (int i = 0; i < B; i++) features_encode_full(s[a + i], persp[a + i], w->x + (size_t)i * FULL_FEATURE_DIM);
        net_forward_sparse(c, w->x, B);
        for (int i = 0; i < B; i++) {
            points[a + i] = c->value[i] * NET_VALUE_SCALE;
            if (tricks) {
                const float *lg = c->aux + (size_t)i * NET_AUX;
                float *o = tricks + (size_t)(a + i) * NET_AUX, mx = lg[0];
                for (int k = 1; k < NET_AUX; k++) if (lg[k] > mx) mx = lg[k];
                double z = 0;
                for (int k = 0; k < NET_AUX; k++) { o[k] = expf(lg[k] - mx); z += o[k]; }
                for (int k = 0; k < NET_AUX; k++) o[k] = (float)(o[k] / z);
            }
        }
    }
    return true;
}
