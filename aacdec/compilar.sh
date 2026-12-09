#!/bin/sh
# Compila kap-aacdec para el Kindle (armhf, Cortex-A9 con NEON), estático con musl, con FAAD2
# (faad2/libfaad, GPL v2 o posterior; coma flotante, que el Cortex-A9 tiene).
# Requiere Zig 0.17 (https://ziglang.org): en el PATH, en ~/tools/zig-*/ o su ruta en ZIG.
set -e
cd "$(dirname "$0")"
[ -n "$ZIG" ] || ZIG=$(command -v zig || ls -d ~/tools/zig-*/zig* 2>/dev/null | tail -n 1)
OBJETIVO="${OBJETIVO:--target arm-linux-musleabihf -mcpu=cortex_a9}"
SALIDA="${SALIDA:-kap-aacdec}"
# los mismos HAVE_* que el CMakeLists.txt de FAAD2 2.11.4, y APPLY_DRC (como su opción por defecto)
"$ZIG" cc $OBJETIVO -O2 -static -s -w \
    -DHAVE_INTTYPES_H=1 -DHAVE_MEMCPY=1 -DHAVE_STRING_H=1 -DHAVE_STRINGS_H=1 \
    -DHAVE_SYS_STAT_H=1 -DHAVE_SYS_TYPES_H=1 -DHAVE_LRINTF=1 -DAPPLY_DRC -DPACKAGE_VERSION='"2.11.4"' \
    -Ifaad2/include -Ifaad2/libfaad \
    -o "$SALIDA" kap-aacdec.c faad2/libfaad/*.c -lm
ls -l "$SALIDA"
# al árbol que se instala (/mnt/us/kap), solo la compilación normal para el PW4
[ "$SALIDA" = kap-aacdec ] && cp kap-aacdec ../kap/bin/kap-aacdec
