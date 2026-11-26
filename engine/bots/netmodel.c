#define _POSIX_C_SOURCE 200809L
#include "bots/netmodel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "features/features.h"

enum { CACHE_MAX = 64 };

typedef struct {
    char path[256];
    long long size, mtime;
    NetModel *m;
} Entry;

static Entry g_cache[CACHE_MAX];
static int g_cache_n;

static NetModel *model_wrap(Net *n, const char *path) {
    NetModel *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->net = n;
    snprintf(m->path, sizeof m->path, "%s", path);
    size_t pos = 0;
    for (int i = 0; i < n->arch.nh && pos + 8 < sizeof m->arch; i++)
        pos += (size_t)snprintf(m->arch + pos, sizeof m->arch - pos, "%s%d", i ? "-" : "", n->arch.h[i]);
    m->generation = n->meta.generation;
    snprintf(m->label, sizeof m->label, "Netz Gen %u (%.50s)", m->generation, m->arch);
    return m;
}

NetModel *netmodel_from_mem(const void *data, size_t len, const char *name, char *err, size_t cap) {
    char e[200];
    Net *n = net_load_mem(data, len, NULL, e, sizeof e);
    if (!n) { snprintf(err, cap, "Modell „%s“ lässt sich nicht laden: %s", name, e); return NULL; }
    if (n->arch.in_dim != FEATURE_DIM) {
        snprintf(err, cap, "Modell „%s“ erwartet %d Eingaben, dieses Programm kodiert %d Merkmale (anderes Merkmalsformat).", name, n->arch.in_dim, FEATURE_DIM);
        net_free(n);
        return NULL;
    }
    NetModel *m = model_wrap(n, name);
    if (!m) { net_free(n); snprintf(err, cap, "Speicher voll"); }
    return m;
}

void netmodel_free(NetModel *m) {
    if (!m) return;
    net_free(m->net);
    free(m);
}

const NetModel *netmodel_get(const char *path, char *err, size_t cap) {
    if (!path || !*path) {
        snprintf(err, cap, "Kein Modell angegeben (z. B. modell=models/gen001.wznn).");
        return NULL;
    }
    if (strlen(path) >= sizeof g_cache[0].path) {
        snprintf(err, cap, "Modellpfad zu lang.");
        return NULL;
    }
    struct stat sb;
    if (stat(path, &sb) != 0) {
        snprintf(err, cap, "Modell „%s“ nicht gefunden.", path);
        return NULL;
    }
    if (!S_ISREG(sb.st_mode)) {
        snprintf(err, cap, "Modell „%s“ ist keine Datei.", path);
        return NULL;
    }
    const NetModel *result = NULL;
    char msg[240] = "";
#pragma omp critical(wizard_netmodel_cache)
    {
        for (int i = 0; i < g_cache_n && !result; i++)
            if (strcmp(g_cache[i].path, path) == 0 && g_cache[i].size == (long long)sb.st_size && g_cache[i].mtime == (long long)sb.st_mtime)
                result = g_cache[i].m;
        if (!result) {
            char e[200];
            Net *n = net_load(path, NULL, e, sizeof e);
            if (!n) {
                snprintf(msg, sizeof msg, "Modell „%s“ lässt sich nicht laden: %s", path, e);
            } else if (n->arch.in_dim != FEATURE_DIM) {
                snprintf(msg, sizeof msg, "Modell „%s“ erwartet %d Eingaben, dieses Programm kodiert %d Merkmale (anderes Merkmalsformat).", path, n->arch.in_dim, FEATURE_DIM);
                net_free(n);
            } else if (g_cache_n >= CACHE_MAX) {
                net_free(n);
                snprintf(msg, sizeof msg, "Zu viele verschiedene Modelle geladen.");
            } else {
                NetModel *m = model_wrap(n, path);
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

const char *netmodel_dir(void) {
    const char *d = getenv("WIZARD_MODELLE");
    return d && *d ? d : "models";
}

bool netmodel_current_path(char *path, size_t cap, char *err, size_t errcap) {
    char idx[300];
    snprintf(idx, sizeof idx, "%s/AKTUELL", netmodel_dir());
    FILE *f = fopen(idx, "r");
    if (!f) {
        snprintf(err, errcap, "Kein Standardmodell: „%s“ fehlt.", idx);
        return false;
    }
    char name[200] = "";
    if (!fgets(name, sizeof name, f)) name[0] = 0;
    fclose(f);
    size_t n = strlen(name);
    while (n && (name[n - 1] == '\n' || name[n - 1] == '\r' || name[n - 1] == ' ' || name[n - 1] == '\t')) name[--n] = 0;
    if (!n || strchr(name, '/')) {
        snprintf(err, errcap, "„%s“ muss einen reinen Dateinamen enthalten (z. B. gen001.wznn).", idx);
        return false;
    }
    int w = snprintf(path, cap, "%s/%s", netmodel_dir(), name);
    if (w < 0 || (size_t)w >= cap) { snprintf(err, errcap, "Modellpfad zu lang."); return false; }
    struct stat sb;
    if (stat(path, &sb) != 0 || !S_ISREG(sb.st_mode)) {
        snprintf(err, errcap, "Das Standardmodell „%s“ (laut %s) gibt es nicht.", path, idx);
        return false;
    }
    return true;
}

const NetModel *netmodel_get_current(char *err, size_t cap) {
    char path[300];
    if (!netmodel_current_path(path, sizeof path, err, cap)) return NULL;
    return netmodel_get(path, err, cap);
}

bool netmodel_set_current(const char *name, char *err, size_t errcap) {
    size_t n = name ? strlen(name) : 0;
    if (!n || strchr(name, '/') || n < 6 || strcmp(name + n - 5, ".wznn") != 0) {
        snprintf(err, errcap, "Erwartet wird ein Dateiname im Ordner %s mit Endung .wznn (ohne Pfad).", netmodel_dir());
        return false;
    }
    char path[300], e[200];
    snprintf(path, sizeof path, "%s/%s", netmodel_dir(), name);
    if (!netmodel_get(path, e, sizeof e)) { snprintf(err, errcap, "%s", e); return false; }
    char idx[300], tmp[320];
    snprintf(idx, sizeof idx, "%s/AKTUELL", netmodel_dir());
    snprintf(tmp, sizeof tmp, "%s.tmp", idx);
    FILE *f = fopen(tmp, "w");
    if (!f) { snprintf(err, errcap, "„%s“ lässt sich nicht schreiben.", tmp); return false; }
    bool ok = fprintf(f, "%s\n", name) > 0;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(tmp, idx) != 0) { remove(tmp); snprintf(err, errcap, "„%s“ lässt sich nicht schreiben.", idx); return false; }
    return true;
}

bool netmodel_policy(const NetModel *m, const InfoState *is_in, const Action *legal, int n, float *p, float *value) {
    if (n <= 0) return false;
    InfoState is = *is_in;
    if (is.phase == PHASE_JUGGLER_PASS) is.current = is.me;   /* Am Tisch ist die Reihenfolge der Weitergaben unbekannt */
    Net *c = net_clone_infer(m->net, 1);
    if (!c) return false;
    float x[FEATURE_DIM];
    uint8_t mask[NUM_ACTIONS];
    int idx[MAX_LEGAL_ACTIONS];
    memset(mask, 0, sizeof mask);
    features_encode(&is, x);
    for (int i = 0; i < n; i++) {
        idx[i] = action_to_index(legal[i]);
        if (idx[i] < 0) { net_free(c); return false; }
        mask[idx[i]] = 1;
    }
    float probs[NUM_ACTIONS], v = 0;
    net_infer(c, x, mask, 1, probs, &v);
    for (int i = 0; i < n; i++) p[i] = probs[idx[i]];
    if (value) *value = v;
    net_free(c);
    return true;
}
