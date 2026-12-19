#!/bin/sh
# Builds Hush.exe with MinGW-w64 (see ../build.sh for how to install it).
set -e
cd "$(dirname "$0")"
CC=${CC:-x86_64-w64-mingw32-gcc}
command -v "$CC" >/dev/null 2>&1 || CC=gcc
"$CC" -O2 -std=c99 -municode -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
  -Wno-misleading-indentation -Wno-missing-field-initializers \
  -mwindows -static -s hush.c -o Hush.exe \
  -lole32 -lwinhttp -lwindowscodecs -luuid -lbcrypt -lws2_32 -lcomctl32 -lm
echo "Built hush/Hush.exe"
