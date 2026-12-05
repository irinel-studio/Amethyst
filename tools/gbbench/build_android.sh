#!/bin/sh
# Compila o benchmark para Android com o NDK (mesmas opções do app).
# Uso: NDK=/caminho/do/ndk ABI=x86_64 ./build_android.sh   (ABI: x86_64 para o AVD, arm64-v8a para celular)
# Depois: adb push gbbench-$ABI /data/local/tmp/gbbench && adb shell /data/local/tmp/gbbench /data/local/tmp/jogo.gbc
set -e
D=$(cd "$(dirname "$0")" && pwd)
SRC="$D/../../android/app/src/main/cpp"
ABI=${ABI:-x86_64}
case "$ABI" in
  x86_64) T=x86_64-linux-android26 ;;
  arm64-v8a) T=aarch64-linux-android26 ;;
  *) echo "ABI desconhecida: $ABI"; exit 1 ;;
esac
HOST=$(ls "$NDK/toolchains/llvm/prebuilt/" | head -n1)
CXX="$NDK/toolchains/llvm/prebuilt/$HOST/bin/clang++"
[ -x "$CXX" ] || CXX="$CXX.exe"
"$CXX" --target=$T -std=c++17 -O3 -DNDEBUG -fno-exceptions -fno-rtti -ffp-contract=fast -funroll-loops -static-libstdc++ \
  -I"$SRC" "$D/gbbench.cpp" "$SRC/gb_core.cpp" "$SRC/gba_core.cpp" "$SRC/audio_engine.cpp" -laaudio -o "$D/gbbench-$ABI"
echo "ok: $D/gbbench-$ABI"
