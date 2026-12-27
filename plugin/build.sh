#!/bin/sh
# Builds Fallout76Movement.dll with MinGW-w64.
set -e
cd "$(dirname "$0")"
${CXX:-x86_64-w64-mingw32-g++} -O2 -shared -static -s -o Fallout76Movement.dll plugin.cpp
