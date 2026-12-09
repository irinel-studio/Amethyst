#!/bin/bash
# Compila a ferramenta de teste do núcleo SNES no Linux/PC.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
CORE="$HERE/../../android/app/src/main/cpp"
g++ -O2 -std=c++17 -Wall -I"$CORE" "$HERE/snes_host.cpp" "$CORE/snes_core.cpp" "$CORE/snes_ppu.cpp" "$CORE/snes_apu.cpp" "$CORE/audio_engine.cpp" -o "${1:-/tmp/snes_host}" -lpthread
