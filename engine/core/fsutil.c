#define _POSIX_C_SOURCE 200809L
#include "core/fsutil.h"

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

bool fs_file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

long long fs_file_size(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_size : -1;
}

uint64_t fnv64_update(uint64_t h, const void *data, size_t len) {
    const uint8_t *p = data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}
