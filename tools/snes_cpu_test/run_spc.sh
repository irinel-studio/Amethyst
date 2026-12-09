#!/bin/bash
# Testa a CPU de som SPC700 do núcleo SNES contra os testes públicos (SingleStepTests/spc700).
# Baixa os testes para uma pasta temporária (nada é salvo no repositório).
# Uso: tools/snes_cpu_test/run_spc.sh [quantos testes por arquivo, padrão 1000]
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
CORE="$HERE/../../android/app/src/main/cpp"
WORK="${TMPDIR:-/tmp}/snes_spc_test"
LIMIT="${1:-1000}"
mkdir -p "$WORK/txt"
g++ -O2 -std=c++17 -I"$CORE" "$HERE/spctest.cpp" -o "$WORK/spctest"
fetch() {
    n=$1
    [ -s "$WORK/txt/$n.txt" ] && return 0
    curl -sSL -o "$WORK/$n.json" "https://raw.githubusercontent.com/SingleStepTests/spc700/main/v1/$n.json"
    python3 -I "$HERE/conv_spc.py" "$WORK/$n.json" "$WORK/txt/$n.txt" "$LIMIT"
    rm -f "$WORK/$n.json"
}
export -f fetch; export WORK HERE LIMIT
for i in $(seq 0 255); do printf "%02x\n" $i; done | xargs -P 8 -I{} bash -c 'fetch {}'
fail=0
for f in "$WORK"/txt/*.txt; do "$WORK/spctest" "$f" > "$WORK/out.txt" || { cat "$WORK/out.txt"; fail=1; }; done
[ $fail = 0 ] && echo "Todas as instruções do SPC700 passaram."
