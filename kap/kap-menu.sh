#!/bin/sh
# KAP dentro del menú desplegable del Kindle: deja corriendo kap-menu (espera a que se abra el menú).
# Corre una copia en /var/tmp (así no queda atado a /mnt/us si el Kindle entra en modo USB),
# la vuelve a lanzar si se cae y, pase lo que pase, devuelve los toques a winmgr (eatTapMode 0).
#   arrancar:  /mnt/us/kap/kap-menu.sh &
#   detener:   kill $(cat /var/tmp/kap-menu.pid)
BIN=/mnt/us/kap/bin/kap-menu
COPIA=/var/tmp/kap-menu.bin
LOG=/var/tmp/kap-menu.log

[ -x "$BIN" ] || exit 0
if [ -f /var/tmp/kap-menu.pid ] && kill -0 "$(cat /var/tmp/kap-menu.pid)" 2>/dev/null; then
    exit 0 # ya corre
fi
echo $$ > /var/tmp/kap-menu.pid

soltar() { lipc-set-prop com.lab126.winmgr eatTapMode 0 >/dev/null 2>&1; }
salir() { [ -n "$HIJO" ] && kill "$HIJO" 2>/dev/null; soltar; rm -f /var/tmp/kap-menu.pid; exit 0; }
trap salir TERM INT HUP

cp "$BIN" "$COPIA" && chmod +x "$COPIA" || exit 1
# la hora local para el registro: musl no lee /etc/localtime; TZ al estilo POSIX (signo invertido)
TZ=$(date +%z | awk '{s=substr($0,1,1); printf "LOC%s%d:%s", (s=="-"?"+":"-"), substr($0,2,2)+0, substr($0,4,2)}')
export TZ
fallos=0
while :; do
    "$COPIA" >>"$LOG" 2>&1 &
    HIJO=$!
    wait $HIJO
    rc=$?
    soltar
    [ $rc -eq 0 ] && break
    fallos=$((fallos + 1))
    echo "$(date +%T) kap-menu terminó con $rc (falla $fallos)" >>"$LOG"
    [ $fallos -ge 5 ] && break # algo anda mal: no insistir
    sleep 2
done
rm -f /var/tmp/kap-menu.pid
