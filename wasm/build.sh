#!/bin/sh
# Baut die Engine als WebAssembly (ES-Modul für Web Worker und Node).
#
#   wasm/build.sh            wasm/engine.js + engine.wasm und wasm/simd/engine.js + engine.wasm (-msimd128)
#   wasm/build.sh tests      zusätzlich die Testprogramme für Node nach build/wasm/ (Regeltests, Vergleich, Golden)
#
# Voraussetzung: emcc im PATH (source ~/emsdk/emsdk_env.sh), Version siehe wasm/EMSDK_VERSION.
set -eu
cd "$(dirname "$0")/.."

want=$(cat wasm/EMSDK_VERSION)
have=$(emcc --version | sed -n '1s/.*) \([0-9][0-9.]*\) .*/\1/p')
[ "$have" = "$want" ] || echo "Hinweis: emcc $have, getestet mit $want (wasm/EMSDK_VERSION)." >&2

ENGINE_SRCS=$(echo engine/core/*.c engine/bots/*.c engine/nn/*.c engine/features/*.c engine/notation/*.c)

# Ohne -fopenmp: core/omp_shim.h ersetzt die OpenMP-Funktionen; die Pragmas und die nur dort benutzten Variablen bleiben ungenutzt.
CFLAGS="-std=c17 -O3 -DNDEBUG -Iengine -Iwasm -Wall -Wextra -Werror -Wno-unknown-pragmas -Wno-unused-variable -Wno-unused-but-set-variable"
EXPORTS="_malloc,_free,_api_load_models,_api_new_game,_api_state,_api_legal,_api_apply,_api_bot_step,_api_bot_begin,_api_bot_slice,_api_events_since,_api_export,_api_import,_api_sha256"
LINK="-sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1 -sFILESYSTEM=0
      -sEXPORTED_FUNCTIONS=$EXPORTS -sEXPORTED_RUNTIME_METHODS=cwrap,HEAPU8"

build_engine() {
    out=$1
    shift
    mkdir -p "$out"
    # shellcheck disable=SC2086
    emcc $CFLAGS "$@" $ENGINE_SRCS wasm/api.c $LINK -o "$out/engine.js"
    echo "== $out/engine.js, $out/engine.wasm"
}

build_engine wasm
build_engine wasm/simd -msimd128

if [ "${1:-}" = "tests" ]; then
    # Testprogramme für Node: echtes Dateisystem (NODERAWFS), damit Tests unter build/ schreiben und Modelle lesen können.
    # test.h nutzt clock_gettime (musl zeigt es erst mit _POSIX_C_SOURCE); Thread-Parameter der Tests bleiben ohne OpenMP ungenutzt.
    TFLAGS="-D_POSIX_C_SOURCE=200809L -Wno-unused-parameter -Itests"
    NODE="-sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB -sEXIT_RUNTIME=1"
    mkdir -p build/wasm
    for t in $(cat wasm/WASM_TESTS); do
        # shellcheck disable=SC2086
        emcc $CFLAGS $TFLAGS tests/$t.c $ENGINE_SRCS $NODE -o build/wasm/$t.js
    done
    for v in basis simd; do
        f=""
        [ $v = simd ] && f=-msimd128
        # shellcheck disable=SC2086
        emcc $CFLAGS $f $TFLAGS wasm/vergleich.c $ENGINE_SRCS $NODE -o build/wasm/vergleich-$v.js
    done
    echo "== Testprogramme in build/wasm/"
fi
