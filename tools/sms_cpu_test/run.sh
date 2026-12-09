#!/bin/bash
# Testa o Z80 do núcleo SMS/GG com os exercitadores de instruções zexdoc e zexall (programas CP/M, 46 bilhões de
# T-states cada, ~40 s). Baixa os .com para uma pasta temporária (nada é salvo no repositório).
# Uso: tools/sms_cpu_test/run.sh
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
CORE="$HERE/../../android/app/src/main/cpp"
WORK="${TMPDIR:-/tmp}/sms_cpu_test"
mkdir -p "$WORK"
g++ -O2 -std=c++17 -I"$CORE" "$HERE/zextest.cpp" -o "$WORK/zextest"
for n in zexdoc zexall; do
    [ -s "$WORK/$n.com" ] || curl -sSL -o "$WORK/$n.com" "https://raw.githubusercontent.com/anotherlin/z80emu/master/testfiles/$n.com"
done
fail=0
for n in zexdoc zexall; do
    "$WORK/zextest" "$WORK/$n.com" > "$WORK/$n.out"
    if grep -E "ERROR|CRC" "$WORK/$n.out" >/dev/null; then grep -vE "OK$" "$WORK/$n.out"; fail=1; else echo "$n: todas as instruções passaram."; fi
done
exit $fail
