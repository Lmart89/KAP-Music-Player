#!/bin/sh
# Compila kap-mp3dec para el Kindle (armhf, Cortex-A9 con NEON), estático con musl.
# Requiere Zig 0.17 (https://ziglang.org): en el PATH, en ~/tools/zig-*/ o su ruta en ZIG.
set -e
cd "$(dirname "$0")"
[ -n "$ZIG" ] || ZIG=$(command -v zig || ls -d ~/tools/zig-*/zig* 2>/dev/null | tail -n 1)
"$ZIG" cc -target arm-linux-musleabihf -mcpu=cortex_a9 -O2 -static -s \
    -Wall -Wno-unused-function -o kap-mp3dec kap-mp3dec.c
ls -l kap-mp3dec
cp kap-mp3dec ../kap/bin/kap-mp3dec # al árbol que se instala (/mnt/us/kap)
