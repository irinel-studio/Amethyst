#!/bin/sh
# Compila o benchmark no PC (Linux/macOS/WSL). Saída: ./gbbench
set -e
D=$(cd "$(dirname "$0")" && pwd)
SRC="$D/../../android/app/src/main/cpp"
${CXX:-clang++} -std=c++17 -O3 -DNDEBUG -fno-exceptions -fno-rtti -ffp-contract=fast -funroll-loops \
  -I"$D/host_stub" -I"$SRC" "$D/gbbench.cpp" "$SRC/gb_core.cpp" "$SRC/gba_core.cpp" "$SRC/audio_engine.cpp" -o "${OUT:-$D/gbbench}"
