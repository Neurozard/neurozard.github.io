#define _POSIX_C_SOURCE 200809L
#include "core/fsutil.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool fs_mkdirs(const char *path) {
    char buf[1024];
    size_t n = strlen(path);
    if (n == 0 || n >= sizeof buf) return false;
    memcpy(buf, path, n + 1);
    for (size_t i = 1; i <= n; i++) {
        if (buf[i] == '/' || buf[i] == 0) {
            char c = buf[i];
            buf[i] = 0;
            if (mkdir(buf, 0777) != 0 && errno != EEXIST) return false;
            buf[i] = c;
        }
    }
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

FILE *fs_tmp_open(const char *final_path, char *tmp, size_t cap) {
    if (snprintf(tmp, cap, "%s.tmp", final_path) >= (int)cap) return NULL;
    return fopen(tmp, "wb");
}

bool fs_tmp_commit(FILE *f, const char *tmp, const char *final_path) {
    bool ok = fflush(f) == 0 && !ferror(f);
    if (ok) fsync(fileno(f));
    if (fclose(f) != 0) ok = false;
    if (ok && rename(tmp, final_path) != 0) ok = false;
    if (!ok) remove(tmp);
    return ok;
}

void fs_tmp_discard(FILE *f, const char *tmp) {
    if (f) fclose(f);
    remove(tmp);
}

static int cmp_names(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

int fs_list(const char *dir, const char *suffix, char ***names) {
    *names = NULL;
    DIR *d = opendir(dir);
    if (!d) return -1;
    int n = 0, cap = 64;
    char **v = malloc(sizeof(char *) * (size_t)cap);
    size_t sl = suffix ? strlen(suffix) : 0;
    struct dirent *e;
    while (v && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (e->d_name[0] == '.' || l < sl || (sl && strcmp(e->d_name + l - sl, suffix) != 0)) continue;
        if (n == cap) {
            cap *= 2;
            char **nv = realloc(v, sizeof(char *) * (size_t)cap);
            if (!nv) break;
            v = nv;
        }
        v[n] = strdup(e->d_name);
        if (v[n]) n++;
    }
    closedir(d);
    if (!v) return -1;
    qsort(v, (size_t)n, sizeof(char *), cmp_names);
    *names = v;
    return n;
}

void fs_free_names(char **names, int n) {
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
}

bool fs_file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

long long fs_file_size(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_size : -1;
}

static uint32_t crc_table[256];

__attribute__((constructor)) static void crc_table_init(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
}

uint32_t crc32_update(uint32_t crc, const void *data, size_t len) {
    const uint32_t *table = crc_table;
    const uint8_t *p = data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

uint64_t fnv64_update(uint64_t h, const void *data, size_t len) {
    const uint8_t *p = data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}
