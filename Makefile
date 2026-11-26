# Nativer Build der Engine und der Tests. WebAssembly: wasm/build.sh.
# Nur relative Pfade verwenden: Ordnernamen können Leerzeichen enthalten.

CC       ?= cc
AR       ?= ar
CPPFLAGS := -Iengine -Iwasm
STD      := -std=c17
WARN     := -Wall -Wextra -Werror

# Optional OpenBLAS für die Matrixmultiplikation des Netzes: make USE_OPENBLAS=1 (andere BLAS: BLAS_LIBS="-lcblas -lblas").
BLAS_LIBS  ?= -lopenblas
BLAS_FLAGS :=
BLAS_LD    :=
ifeq ($(USE_OPENBLAS),1)
BLAS_FLAGS := -DWIZARD_BLAS
BLAS_LD    := $(BLAS_LIBS)
endif

REL_CFLAGS  := $(STD) -O3 -march=native -fopenmp -DNDEBUG $(WARN) $(BLAS_FLAGS)
DBG_CFLAGS  := $(STD) -O0 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fopenmp $(WARN) $(BLAS_FLAGS)
DBG_LDFLAGS := -fsanitize=address,undefined -fopenmp -lm $(BLAS_LD)
# Messung-Build: feste Flags unabhängig vom Rechner (AVX2, keine FMA-Verschmelzung); nur dafür gelten die Golden-Hashes.
MSG_CFLAGS  := $(STD) -O3 -march=x86-64-v3 -fopenmp -DNDEBUG $(WARN) -ffp-contract=off -fno-fast-math

REL_DIR := build/release
DBG_DIR := build/debug
MSG_DIR := build/messung

SRCS      := $(wildcard engine/*/*.c)
TEST_SRCS := $(wildcard tests/test_*.c)
TEST_BINS := $(TEST_SRCS:tests/%.c=$(DBG_DIR)/tests/%)

.PHONY: all release debug test check messung test-golden vergleich clean

all: release

release: $(REL_DIR)/libengine.a
debug: $(DBG_DIR)/libengine.a

# Die Tests laufen ohne Modell-Index (WIZARD_MODELLE zeigt auf einen leeren Ordner): kein Test hängt von den Modellen ab.
test check: export WIZARD_MODELLE := build/test-keine-modelle

# make test: kleiner Umfang (< 30 s); make check: voller Umfang (WIZARD_CHECK=1).
test: $(TEST_BINS)
	@set -e; for t in $(TEST_BINS); do echo "== $$t"; ./$$t; done
	@echo "== Alle Tests grün (kleiner Umfang; make check für den vollen)."

check: $(TEST_BINS)
	@set -e; for t in $(TEST_BINS); do echo "== $$t"; WIZARD_CHECK=1 ./$$t; done
	@echo "== Alle Tests grün (voller Umfang)."

# make test-golden: je Spielerzahl 3–6 und je Bot (heuristik, such 100 Welten, netz, such+wert+prior) 200 Runden, SHA-256 über alle
# Aktionen und Punkte, Vergleich mit tests/golden/; einmal mit 1 und einmal mit 8 Threads.
GOLDEN_ARGS := --policy models/gen004.wznn --wert models/wert006.wznn --datei tests/golden/gen004-wert006.sha256

messung: $(MSG_DIR)/golden $(MSG_DIR)/vergleich

test-golden: $(MSG_DIR)/golden
	./$(MSG_DIR)/golden $(GOLDEN_ARGS) --threads 1
	./$(MSG_DIR)/golden $(GOLDEN_ARGS) --threads 8

# Gegenstück zu build/wasm/vergleich-*.js (wasm/vergleich.sh).
vergleich: $(MSG_DIR)/vergleich

clean:
	rm -rf build

$(REL_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(REL_CFLAGS) $(CPPFLAGS) -MMD -MP -c $< -o $@

$(DBG_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(DBG_CFLAGS) $(CPPFLAGS) -MMD -MP -c $< -o $@

$(MSG_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(MSG_CFLAGS) $(CPPFLAGS) -MMD -MP -c $< -o $@

$(REL_DIR)/libengine.a: $(SRCS:%.c=$(REL_DIR)/%.o)
	$(AR) rcs $@ $^

$(DBG_DIR)/libengine.a: $(SRCS:%.c=$(DBG_DIR)/%.o)
	$(AR) rcs $@ $^

$(MSG_DIR)/libengine.a: $(SRCS:%.c=$(MSG_DIR)/%.o)
	$(AR) rcs $@ $^

$(DBG_DIR)/tests/%: tests/%.c $(DBG_DIR)/libengine.a
	@mkdir -p $(@D)
	$(CC) $(DBG_CFLAGS) $(CPPFLAGS) -Itests -MMD -MP $< $(DBG_DIR)/libengine.a -o $@ $(DBG_LDFLAGS)

$(MSG_DIR)/golden: tests/golden_main.c $(MSG_DIR)/libengine.a
	$(CC) $(MSG_CFLAGS) $(CPPFLAGS) -MMD -MP $< $(MSG_DIR)/libengine.a -o $@ -fopenmp -lm

$(MSG_DIR)/vergleich: wasm/vergleich.c $(MSG_DIR)/libengine.a
	$(CC) $(MSG_CFLAGS) $(CPPFLAGS) -MMD -MP $< $(MSG_DIR)/libengine.a -o $@ -fopenmp -lm

-include $(wildcard build/*/*/*.d build/*/*/*/*.d build/*/tests/*.d build/*/*.d)
