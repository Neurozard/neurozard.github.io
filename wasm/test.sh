#!/bin/sh
# Tests der WebAssembly-Builds unter Node: alle Testprogramme aus wasm/WASM_TESTS und der Worker-Test.
# Voraussetzung: wasm/build.sh tests.
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/test-keine-modelle
for t in $(cat wasm/WASM_TESTS); do
    echo "== build/wasm/$t.js"
    WIZARD_MODELLE=build/test-keine-modelle node "build/wasm/$t.js"
done
echo "== wasm/test_worker.mjs (schwer)"
node wasm/test_worker.mjs --stufe schwer
echo "== wasm/test_worker.mjs --simd (mittel)"
node wasm/test_worker.mjs --simd --stufe mittel
echo "== Alle WebAssembly-Tests grün."
