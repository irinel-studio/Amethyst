#!/bin/bash
# Compila a ferramenta de teste do núcleo Master System / Game Gear no Linux/PC.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
CORE="$HERE/../../android/app/src/main/cpp"
g++ -O2 -std=c++17 -Wall -Wextra -I"$CORE" "$HERE/sms_host.cpp" "$CORE/sms_core.cpp" "$CORE/audio_engine.cpp" -o "${1:-/tmp/sms_host}" -lpthread
