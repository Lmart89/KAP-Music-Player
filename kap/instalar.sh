#!/bin/sh
# Instala (o actualiza, o quita) KAP en el Kindle. Se puede correr las veces que haga falta.
#
#   sh /mnt/us/kap/instalar.sh            instalar o actualizar
#   sh /mnt/us/kap/instalar.sh --quitar   quitar el arranque automático (los archivos quedan)
#   sh /mnt/us/kap/instalar.sh --revisar  solo mirar, sin cambiar nada
#
# Requisitos: Kindle con jailbreak (firmware 5.x, hard-float, probado en el PW4 5.18.1.1.1) y
# los archivos ya copiados: la carpeta kap en /mnt/us/kap y los lanzadores en /mnt/us/documents.
#
# Qué hace:
#  1. Revisa el Kindle: lo que KAP necesita del sistema (lipc, GStreamer 0.10 con mixersink).
#  2. Deja ejecutables los programas de bin/ y los .sh.
#  3. Crea /mnt/us/music si no existe.
#  4. Instala /etc/upstart/kapd.conf (kapd arranca al encender; él lanza kap-menu.sh).
#     Es el único archivo que se toca fuera de /mnt/us (con mntroot rw, y vuelve a ro).
#  5. Arranca kapd y kap-menu. Si ya corrían y el programa cambió, los reinicia (la música se
#     pausa un momento: kapd guarda dónde iba). Si no cambió nada, no los toca.
# Registro: /mnt/us/kap/instalar.log

DIR="$(cd "$(dirname "$0")" && pwd)"
LOG="${DIR}/instalar.log"
MODO="instalar"
case "$1" in
    --quitar) MODO="quitar" ;;
    --revisar) MODO="revisar" ;;
    "" | --instalar) ;;
    *) echo "uso: sh $0 [--quitar | --revisar]"; exit 2 ;;
esac
CONF_ORIGEN="${DIR}/sistema/kapd.conf"
CONF="/etc/upstart/kapd.conf"
ERRORES=0
AVISOS=0

: >"$LOG"
decir() { echo "$*"; echo "$*" >>"$LOG"; }
bien() { decir "  bien:  $*"; }
aviso() { decir "  aviso: $*"; AVISOS=$((AVISOS + 1)); }
error() { decir "  ERROR: $*"; ERRORES=$((ERRORES + 1)); }
iguales() { [ -f "$1" ] && [ -f "$2" ] && [ "$(md5sum <"$1")" = "$(md5sum <"$2")" ]; }

# /etc está en la partición del sistema, que suele estar en solo lectura
ESCRIBIR_ROOT=""
abrir_sistema() {
    if touch /etc/upstart/.kap-prueba 2>/dev/null; then
        rm -f /etc/upstart/.kap-prueba
    else
        mntroot rw >/dev/null 2>&1 && ESCRIBIR_ROOT="si"
    fi
}
cerrar_sistema() {
    sync
    [ -n "$ESCRIBIR_ROOT" ] && mntroot ro >/dev/null 2>&1
    ESCRIBIR_ROOT=""
}

detener_menu() {
    if [ -f /var/tmp/kap-menu.pid ]; then
        kill "$(cat /var/tmp/kap-menu.pid)" 2>/dev/null
        sleep 1
    fi
    # el envoltorio lo hace al salir, pero por si acaso: devolver los toques al Kindle
    lipc-set-prop com.lab126.winmgr eatTapMode 0 >/dev/null 2>&1
}

detener_kapd() {
    if pidof kapd.bin >/dev/null 2>&1; then
        /var/tmp/kapd.bin -c quit >/dev/null 2>&1
        n=0
        while pidof kapd.bin >/dev/null 2>&1 && [ $n -lt 10 ]; do sleep 1; n=$((n + 1)); done
    fi
}

decir "KAP: $MODO ($(date '+%Y-%m-%d %H:%M'), carpeta $DIR)"

# ---------------------------------------------------------------------------------------------
if [ "$MODO" = "quitar" ]; then
    detener_menu
    if pidof kap-menu.bin >/dev/null 2>&1; then error "kap-menu sigue en marcha"
    else bien "kap-menu detenido (los toques del menú vuelven al Kindle)"; fi
    detener_kapd
    if pidof kapd.bin >/dev/null 2>&1; then error "kapd sigue en marcha"
    else bien "kapd detenido (la música para)"; fi
    if [ -f "$CONF" ]; then
        abrir_sistema
        rm -f "$CONF" && bien "quitado $CONF: KAP ya no arranca al encender" || error "no se pudo borrar $CONF"
        cerrar_sistema
    else
        bien "no estaba el arranque automático"
    fi
    decir "Listo. Los archivos siguen en $DIR y en /mnt/us/documents (KAP.sh y"
    decir "KAP Installer.sh): bórralos por USB si ya no quieres KAP. La música no se toca."
    exit $ERRORES
fi

# ---------------------------------------------------------------------------------------------
decir "1. El Kindle"
[ "$(uname -m)" = "armv7l" ] && bien "procesador ARMv7" || error "procesador $(uname -m): KAP es para Kindles ARMv7 (PW4 y similares)"
[ -f /etc/prettyversion.txt ] && bien "$(head -n 1 /etc/prettyversion.txt | sed 's/ (.*//')"
for p in lipc-set-prop lipc-get-prop lipc-wait-event gst-launch-0.10 dbus-send; do
    command -v $p >/dev/null 2>&1 || error "falta $p en el sistema"
done
gst-inspect-0.10 mixersink >/dev/null 2>&1 && bien "sonido: GStreamer 0.10 con mixersink (Bluetooth)" \
    || error "no está mixersink de GStreamer: este Kindle no tiene el camino de audio que usa KAP"
if command -v fbset >/dev/null 2>&1 && fbset 2>/dev/null | grep -q '"1072x1448'; then
    bien "pantalla 1072x1448 (KAP en el menú desplegable funciona)"
else
    aviso "pantalla distinta de 1072x1448: KAP en el menú desplegable solo está hecho para el PW4"
fi
if [ -f /mnt/us/koreader/reader.lua ] && [ -f /mnt/us/koreader/luajit ]; then
    bien "KOReader en /mnt/us/koreader (para la app completa, KAP.sh)"
else
    aviso "no está KOReader en /mnt/us/koreader: la app completa (KAP.sh) no abrirá; el menú desplegable sí"
fi

decir "2. Los archivos de KAP"
for f in bin/kapd bin/kap-mp3dec bin/kap-aacdec bin/kap-play.sh bin/kap-radio.sh bin/kap-menu \
    kap.sh kap-menu.sh emisoras.txt sistema/kapd.conf app/kap_app.lua app/bsh_arranque.lua; do
    [ -f "${DIR}/$f" ] || error "falta $DIR/$f"
done
for f in "KAP.sh"; do
    [ -f "/mnt/us/documents/$f" ] && bien "lanzador /mnt/us/documents/$f" || aviso "falta el lanzador /mnt/us/documents/$f (cópialo por USB)"
done
if [ "$MODO" = "instalar" ]; then
    chmod +x "${DIR}"/bin/* "${DIR}"/*.sh 2>/dev/null
fi
[ -d /mnt/us/music ] || { [ "$MODO" = "instalar" ] && mkdir -p /mnt/us/music && bien "creada /mnt/us/music (pon ahí tus MP3)"; }
[ -d /mnt/us/music ] && bien "música en /mnt/us/music ($(find /mnt/us/music -iname '*.mp3' 2>/dev/null | wc -l) MP3)"

if [ $ERRORES -gt 0 ]; then
    decir "No se instaló nada: hay $ERRORES error(es). Detalle en $LOG"
    exit 1
fi

decir "3. Arranque automático ($CONF)"
if iguales "$CONF_ORIGEN" "$CONF"; then
    bien "ya instalado y al día"
elif [ "$MODO" = "revisar" ]; then
    [ -f "$CONF" ] && aviso "instalado pero distinto del de $CONF_ORIGEN" || aviso "no instalado"
else
    abrir_sistema
    if cp "$CONF_ORIGEN" "$CONF" && chmod 644 "$CONF" && iguales "$CONF_ORIGEN" "$CONF"; then
        bien "instalado: kapd arrancará al encender el Kindle, y él lanzará kap-menu"
    else
        error "no se pudo copiar a $CONF"
    fi
    cerrar_sistema
fi

decir "4. Servicios"
KAPD_CORRE=""; MENU_CORRE=""
pidof kapd.bin >/dev/null 2>&1 && KAPD_CORRE="si"
[ -f /var/tmp/kap-menu.pid ] && kill -0 "$(cat /var/tmp/kap-menu.pid)" 2>/dev/null && MENU_CORRE="si"
if [ "$MODO" = "revisar" ]; then
    [ -n "$KAPD_CORRE" ] && bien "kapd corre" || aviso "kapd no corre"
    [ -n "$MENU_CORRE" ] && bien "kap-menu corre" || aviso "kap-menu no corre"
    iguales "${DIR}/bin/kapd" /var/tmp/kapd.bin || [ -z "$KAPD_CORRE" ] || aviso "kapd corre una versión anterior"
    iguales "${DIR}/bin/kap-menu" /var/tmp/kap-menu.bin || [ -z "$MENU_CORRE" ] || aviso "kap-menu corre una versión anterior"
else
    if [ -n "$MENU_CORRE" ] && ! iguales "${DIR}/bin/kap-menu" /var/tmp/kap-menu.bin; then
        detener_menu; MENU_CORRE=""; bien "kap-menu: versión nueva, reiniciado"
    fi
    if [ -n "$KAPD_CORRE" ] && ! iguales "${DIR}/bin/kapd" /var/tmp/kapd.bin; then
        detener_kapd; KAPD_CORRE=""; bien "kapd: versión nueva, reiniciado (en pausa)"
    fi
    if [ -z "$KAPD_CORRE" ]; then
        # lo mismo que hace el arranque: una copia en /var/tmp, en segundo plano (lanza kap-menu)
        cp "${DIR}/bin/kapd" /var/tmp/kapd.bin && chmod +x /var/tmp/kapd.bin && /var/tmp/kapd.bin -d "$DIR"
        sleep 2
        pidof kapd.bin >/dev/null 2>&1 && bien "kapd en marcha" || error "kapd no arrancó (mira $DIR/kapd.log)"
    else
        bien "kapd ya corría, al día"
    fi
    if [ -z "$MENU_CORRE" ]; then
        # kapd lo lanza al arrancar; si kapd ya corría, hay que lanzarlo aquí (no se duplica)
        ("${DIR}/kap-menu.sh" </dev/null >/dev/null 2>&1 &)
        sleep 2
    fi
    [ -f /var/tmp/kap-menu.pid ] && kill -0 "$(cat /var/tmp/kap-menu.pid)" 2>/dev/null \
        && bien "kap-menu en marcha (abre el menú desplegable)" || aviso "kap-menu no corre (mira /var/tmp/kap-menu.log)"
fi

if [ $ERRORES -gt 0 ]; then
    decir "Terminó con $ERRORES error(es) y $AVISOS aviso(s). Detalle en $LOG"
    exit 1
fi
decir "Listo ($AVISOS aviso(s)). Abre KAP desde la biblioteca o el menú desplegable."
exit 0
