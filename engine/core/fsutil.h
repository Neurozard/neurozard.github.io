/* Kleine Dateihelfer (nur libc/POSIX): Ordner anlegen, atomar schreiben, Ordner auflisten, Prüfsummen. */
#ifndef WIZARD_CORE_FSUTIL_H
#define WIZARD_CORE_FSUTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Legt den Ordner samt Eltern an (wie mkdir -p). */
bool fs_mkdirs(const char *path);
/* Öffnet `<final>.tmp` zum Schreiben (Binär). `tmp` bekommt den Namen. */
FILE *fs_tmp_open(const char *final_path, char *tmp, size_t cap);
/* Schreibt zu Ende, fsync, benennt `tmp` in `final_path` um. false bei Fehler (die .tmp-Datei wird dann gelöscht). */
bool fs_tmp_commit(FILE *f, const char *tmp, const char *final_path);
/* Wirft die .tmp-Datei weg. */
void fs_tmp_discard(FILE *f, const char *tmp);

/* Namen der regulären Dateien in `dir`, die auf `suffix` enden (ohne Pfad), aufsteigend sortiert. Gibt die Zahl
 * zurück (−1 bei Fehler, z. B. Ordner fehlt). Mit fs_free_names freigeben. */
int fs_list(const char *dir, const char *suffix, char ***names);
void fs_free_names(char **names, int n);

bool fs_file_exists(const char *path);
/* Größe in Bytes, −1 bei Fehler. */
long long fs_file_size(const char *path);

uint32_t crc32_update(uint32_t crc, const void *data, size_t len);
/* FNV-1a 64 Bit. */
uint64_t fnv64_update(uint64_t h, const void *data, size_t len);
#define FNV64_INIT 0xCBF29CE484222325ULL

#endif
