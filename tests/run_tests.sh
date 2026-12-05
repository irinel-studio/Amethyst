#!/usr/bin/env bash
# Testes de compatibilidade dos núcleos GB/GBC e GBA, rodando no PC (sem Android).
# Baixa ROMs de teste públicas (Blargg e jsmolka) para uma pasta temporária; nada é commitado.
# Uso: tests/run_tests.sh [pasta_de_roms_de_teste]
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${1:-/tmp/amethyst-test-roms}"
BIN="$WORK/rom_runner"
CPP="$ROOT/android/app/src/main/cpp"
mkdir -p "$WORK"

echo "== Compilando os núcleos para o PC"
g++ -std=c++17 -O2 -I"$ROOT/tests/host/stub" -I"$CPP" \
  "$ROOT/tests/host/rom_runner.cpp" "$ROOT/tests/host/audio_stub.cpp" \
  "$CPP/gb_core.cpp" "$CPP/gba_core.cpp" -o "$BIN" || exit 2

[ -d "$WORK/gb-test-roms" ]  || git clone -q --depth 1 https://github.com/retrio/gb-test-roms "$WORK/gb-test-roms" || exit 2
[ -d "$WORK/gba-tests" ]     || git clone -q --depth 1 https://github.com/jsmolka/gba-tests "$WORK/gba-tests" || exit 2

pass=0; fail=0; failed=()
run() { # sistema rom frames
  local name="${2#$WORK/}"
  if [ ! -f "$2" ]; then echo "  ??  $name (arquivo não existe)"; fail=$((fail+1)); failed+=("$name"); return; fi
  if timeout 120 "$BIN" "$1" "$2" "$3" >/tmp/rr.out 2>&1; then
    echo "  OK  $name"; pass=$((pass+1))
  else
    echo "  FALHOU  $name -> $(tail -n1 /tmp/rr.out)"; fail=$((fail+1)); failed+=("$name")
  fi
}

echo "== Game Boy / Game Boy Color (Blargg)"
for f in "$WORK"/gb-test-roms/cpu_instrs/individual/*.gb \
         "$WORK"/gb-test-roms/instr_timing/instr_timing.gb \
         "$WORK"/gb-test-roms/mem_timing/individual/*.gb; do
  run gb "$f" 3600
done

echo "== Game Boy Advance (jsmolka)"
for t in arm thumb memory; do
  run gba "$WORK/gba-tests/$t/$t.gba" 600
done

total=$((pass+fail))
echo
echo "RESULTADO: $pass de $total testes passaram ($((100*pass/total))%)"
[ "$fail" -eq 0 ] || { printf 'Falharam:\n'; printf '  - %s\n' "${failed[@]}"; exit 1; }
