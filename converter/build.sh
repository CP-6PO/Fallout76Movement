#!/bin/sh
# Builds Convert.exe with MinGW-w64 (any recent version). On Windows, run it from an MSYS2 MinGW 64-bit shell.
set -e
cd "$(dirname "$0")"
CXX=${CXX:-x86_64-w64-mingw32-g++-posix}; CC=${CC:-x86_64-w64-mingw32-gcc-posix}
$CC -O2 -c -Iminiz miniz/miniz.c miniz/miniz_tdef.c miniz/miniz_tinfl.c
$CXX -std=c++17 -O2 -s -static -Wall -Wno-parentheses -Wno-misleading-indentation -Iminiz -o ${1:-Convert.exe} *.cpp miniz.o miniz_tdef.o miniz_tinfl.o ${LIBS--lole32 -lshell32 -ladvapi32}
rm -f miniz.o miniz_tdef.o miniz_tinfl.o
