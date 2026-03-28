#!/usr/bin/env bash
set -e

ROOT="$(cd "$(dirname "$0")" && pwd)"
SRC="$ROOT/src"
INC="$ROOT/include"
LIB="$ROOT/lib"
OUT="$ROOT/target_lock.exe"

FILES=(
  "$SRC/main.c"
  "$SRC/tracker.c"
  "$SRC/image_proc.c"
)

echo "Compilando target_lock..."

x86_64-w64-mingw32-gcc \
  "${FILES[@]}" \
  -I"$INC" \
  -I"$SRC" \
  -L"$LIB" \
  -lSDL3 \
  -mconsole \
  -o "$OUT"