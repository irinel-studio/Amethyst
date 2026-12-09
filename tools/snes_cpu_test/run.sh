#!/bin/bash
# Testa a CPU 65816 do núcleo SNES contra os testes públicos de instrução (SingleStepTests/65816).
# Baixa os arquivos de teste para uma pasta temporária (nada é salvo no repositório).
# Uso: tools/snes_cpu_test/run.sh [quantos testes por arquivo, padrão 1500]
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
CORE="$HERE/../../android/app/src/main/cpp"
WORK="${TMPDIR:-/tmp}/snes_cpu_test"
LIMIT="${1:-1500}"
mkdir -p "$WORK/txt"
g++ -O2 -std=c++17 -I"$CORE" "$HERE/cputest.cpp" -o "$WORK/cputest"
fetch() {
    n=$1
    [ -s "$WORK/txt/$n.txt" ] && return 0
    curl -sSL -o "$WORK/$n.json" "https://raw.githubusercontent.com/SingleStepTests/65816/main/v1/$n.json"
    python3 -I "$HERE/conv.py" "$WORK/$n.json" "$WORK/txt/$n.txt" "$LIMIT"
    rm -f "$WORK/$n.json"
}
export -f fetch; export WORK HERE LIMIT
for i in $(seq 0 255); do h=$(printf "%02x" $i); echo $h.n; echo $h.e; done | xargs -P 8 -I{} bash -c 'fetch {}'
fail=0
for f in "$WORK"/txt/*.txt; do "$WORK/cputest" "$f" > "$WORK/out.txt" || { cat "$WORK/out.txt"; fail=1; }; done
[ $fail = 0 ] && echo "Todas as instruções passaram."
