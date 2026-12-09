#!/bin/sh
# KAP: radio por internet por el Bluetooth del Kindle (lo lanza app/kap_motor.lua en segundo plano).
# Uso: kap-radio.sh url archivo_volumen archivo_pid [archivo_estado]
#
#   curl (la emisora) | kap-aacdec -H (AAC en ADTS → PCM estéreo) | gst-launch … mixersink
#
# kap-aacdec escribe primero una línea «frecuencia canales»: la lee `read` (que en una tubería lee
# byte a byte, sin comerse el sonido) y con ella se abre gst-launch, que se queda con el resto.
# Si la conexión se cae o el decodificador se para, vuelve a conectar tras 1, 2, 4… hasta 30 s;
# tras 12 intentos seguidos sin sonido, se rinde. El estado va a archivo_estado: conectando,
# sonando o error (lo lee el motor). Para pararlo: matar este script y luego gst-launch con SIGINT
# (su PID está en archivo_pid), en ese orden, para que no vuelva a conectar.
BIN="$(dirname "$0")"
URL="$1"; VOL="$2"; PIDF="$3"; ESTADO="${4:-/dev/null}"

espera=1
intentos=0
while :; do
    echo conectando >"$ESTADO"
    inicio=$(date +%s)
    curl -s -L -N --connect-timeout 15 --speed-limit 1000 --speed-time 20 -A "KAP/1.0" "$URL" \
        | "$BIN/kap-aacdec" -H -V "$VOL" \
        | sh -c 'read HZ CH || exit 3
            echo sonando >"$2"
            echo $$ >"$1"
            exec gst-launch-0.10 -q fdsrc fd=0 blocksize=8192 ! identity single-segment=true ! \
                "audio/x-raw-int,rate=${HZ},channels=${CH},width=16,depth=16,signed=true,endianness=1234" ! \
                mixersink stream-type=Music' sh "$PIDF" "$ESTADO"
    rm -f "$PIDF"
    # sonó un buen rato: los intentos vuelven a empezar
    if [ $(( $(date +%s) - inicio )) -ge 60 ]; then espera=1; intentos=0; fi
    intentos=$((intentos + 1))
    if [ "$intentos" -gt 12 ]; then echo error >"$ESTADO"; exit 1; fi
    echo conectando >"$ESTADO"
    sleep "$espera"
    espera=$((espera * 2)); [ "$espera" -gt 30 ] && espera=30
done
