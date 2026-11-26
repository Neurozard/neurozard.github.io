#!/bin/sh
# Vergleich nativ (make vergleich) gegen WebAssembly (wasm/build.sh tests), Ausgaben nach build/vergleich/.
#   wasm/vergleich.sh            Heuristik-Partien, Netz- und Such-Entscheidungen
#   wasm/vergleich.sh golden     zusätzlich die Golden-Hashes (dauert unter Node etwa 20 min)
set -eu
cd "$(dirname "$0")/.."
V=build/vergleich
mkdir -p $V
run() {   # run <name> <feld> <argumente …>: nativ, WASM und WASM+SIMD; verglichen wird Feld <feld> jeder Zeile
    name=$1
    field=$2
    shift 2
    ./build/messung/vergleich "$@" > $V/$name-nativ.txt
    node build/wasm/vergleich-basis.js "$@" > $V/$name-wasm.txt
    node build/wasm/vergleich-simd.js "$@" > $V/$name-simd.txt
    for v in wasm simd; do
        paste -d' ' $V/$name-nativ.txt $V/$name-$v.txt | awk -v n="$name" -v v="$v" -v f="$field" \
            '{ t++; if ($f == $(NF / 2 + f)) g++ } END { printf "%-12s %-5s %d/%d gleich (%.2f %%)\n", n, v, g, t, 100 * g / t }'
    done
}
for n in 3 4 5 6; do run heuristik-$n 3 partien heuristik $n 50 $((700000 + n * 1000)); done
run netz 2 entscheidungen mittel 2400 900000
run such100 2 entscheidungen such:samples=100,threads=1 2400 900000
if [ "${1:-}" = "golden" ]; then
    node build/wasm/vergleich-basis.js golden 200 > $V/golden-wasm.txt
    node build/wasm/vergleich-simd.js golden 200 > $V/golden-simd.txt
    for v in wasm simd; do
        grep -v '^#' wasm/golden/gen004-wert006.sha256 | cmp - $V/golden-$v.txt
        echo "Golden $v: alle 16 Hashes gleich"
    done
fi
