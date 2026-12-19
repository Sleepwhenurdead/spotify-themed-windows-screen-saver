#!/bin/sh
# Builds NowPlaying.scr (a Windows screensaver) with MinGW-w64.
#   Debian/Ubuntu:  sudo apt install gcc-mingw-w64-x86-64
#   Windows (MSYS2): pacman -S mingw-w64-x86_64-gcc   then run this from the MinGW64 shell
set -e
CC=${CC:-x86_64-w64-mingw32-gcc}
command -v "$CC" >/dev/null 2>&1 || CC=gcc
"$CC" -O2 -std=c99 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
  -Wno-misleading-indentation -Wno-missing-field-initializers \
  -mwindows -static -s nowplaying.c -o NowPlaying.scr \
  -lole32 -lwinhttp -lwindowscodecs -luuid -lksuser -lbcrypt -lws2_32 -lm
echo "Built NowPlaying.scr"
