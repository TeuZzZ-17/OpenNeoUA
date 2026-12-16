#!/usr/bin/env bash
# Invoked from the repository root by OpenNeoUA_Tools.bat.
set -e
export PATH="$PATH:/c/Program Files/LLVM/bin"
for tool in clang clang++ ld.lld; do
    command -v "$tool" >/dev/null || { echo "Missing $tool. Install LLVM with LLD." >&2; exit 1; }
done

extra=()
if command -v ccache >/dev/null; then
    extra+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi
# Drop GCC's cached compiler detection on the first Clang build.
if [[ -f Data/Build/CMakeCache.txt ]] &&
   ! grep -Fq 'CMAKE_CXX_COMPILER_TARGET:UNINITIALIZED=x86_64-w64-windows-gnu' Data/Build/CMakeCache.txt; then
    extra+=(--fresh)
fi
flags="-O2 -g1 -DNDEBUG"
if [[ -n ${UA_FULL_DEBUG:-} ]]; then flags="-O2 -g -DNDEBUG"; fi
cmake -G Ninja -S Data/src -B Data/Build "${extra[@]}" \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_C_COMPILER_TARGET=x86_64-w64-windows-gnu \
    -DCMAKE_CXX_COMPILER_TARGET=x86_64-w64-windows-gnu \
    -DCMAKE_SYSROOT="$(cygpath -m /mingw64)" -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_C_FLAGS_RELWITHDEBINFO=$flags" \
    "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=$flags"
ninja -C Data/Build -j"${UA_JOBS:-8}" OpenNeoUA_Engine OpenNeoUA
