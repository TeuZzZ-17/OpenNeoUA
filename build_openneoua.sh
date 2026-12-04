#!/usr/bin/env bash
# Compila OpenNeoUA (Launcher + Engine) con CMake + Ninja dalla root OpenNeoUA.
# Su Windows lo chiama OpenNeoUA_Tools.bat; su Linux puo' essere lanciato direttamente.
#
# Variabili opzionali:
#   UA_JOBS        compilazioni in parallelo (default 8)
#   UA_FULL_DEBUG  =1 per simboli di debug completi (-g) invece di -g1
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"

JOBS="${UA_JOBS:-8}"
extra=()

if command -v ccache >/dev/null 2>&1; then
    extra+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
    echo "[veloce] ccache attivo"
else
    echo "[consiglio] ccache non installato"
fi

if command -v ld.lld >/dev/null 2>&1; then
    extra+=(-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld -DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=lld)
    echo "[veloce] linker lld attivo"
fi

flags="-O2 -g1 -DNDEBUG"
if [ -n "${UA_FULL_DEBUG:-}" ]; then
    flags="-O2 -g -DNDEBUG"
fi

cmake -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    "-DCMAKE_C_FLAGS_RELWITHDEBINFO=$flags" "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=$flags" \
    "${extra[@]}" -S Data/src -B Data/Build

echo "[build] ninja (OpenNeoUA + OpenNeoUA_Engine) con $JOBS lavori in parallelo"
ninja -C Data/Build -j"$JOBS" OpenNeoUA_Engine OpenNeoUA

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        ;;
    *)
        mkdir -p bin
        cp -f Data/Build/OpenNeoUA ./OpenNeoUA
        cp -f Data/Build/OpenNeoUA_Engine ./bin/OpenNeoUA_Engine
        chmod +x ./OpenNeoUA ./bin/OpenNeoUA_Engine
        echo "[deploy] ./OpenNeoUA e ./bin/OpenNeoUA_Engine aggiornati"
        ;;
esac
