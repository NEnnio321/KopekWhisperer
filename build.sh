#!/bin/sh
# Cross-compile on Linux/macOS with mingw-w64 (or run the same g++ line in MSYS2 on Windows).
set -e
cd "$(dirname "$0")/src"
[ -f secret.h ] || { echo "Create src/secret.h from src/secret.example.h first."; exit 1; }
x86_64-w64-mingw32-windres app.rc -O coff -o app.res.o
x86_64-w64-mingw32-g++ -O2 -std=c++17 -municode -mwindows -static -static-libgcc -static-libstdc++ -s \
  main.cpp app.res.o -o ../KopekWhisperer.exe \
  -lcomctl32 -lcomdlg32 -lshell32 -lole32 -luuid -lbcrypt -lgdiplus -ldwmapi -luxtheme -ladvapi32
echo "Built KopekWhisperer.exe"
