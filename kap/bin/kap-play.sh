#!/bin/sh
# KAP: reproduce un MP3 por el Bluetooth del Kindle (lo lanza app/kap_motor.lua en segundo plano).
# Uso: kap-play.sh archivo.mp3 inicio_ms frecuencia canales archivo_volumen archivo_pid
#
# identity single-segment=true es obligatorio: sin él mixersink recorta el primer bloque y el
# mezclador de Amazon (audiomgrd) se queda esperando para siempre.
BIN="$(dirname "$0")"
ARCHIVO="$1"; INICIO="$2"; HZ="$3"; CH="$4"; VOL="$5"; PIDF="$6"

"${BIN}/kap-mp3dec" -s "${INICIO}" -V "${VOL}" "${ARCHIVO}" | gst-launch-0.10 -q \
    fdsrc fd=0 blocksize=8192 ! identity single-segment=true ! \
    "audio/x-raw-int,rate=${HZ},channels=${CH},width=16,depth=16,signed=true,endianness=1234" ! \
    mixersink stream-type=Music &
GST=$!
echo "${GST}" >"${PIDF}"
wait "${GST}"
rm -f "${PIDF}"
