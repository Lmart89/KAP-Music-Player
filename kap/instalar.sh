#!/bin/sh
# Instala (o actualiza, o quita) KAP en el Kindle. Se puede correr las veces que haga falta.
#
#   sh /mnt/us/kap/instalar.sh            instalar o actualizar
#   sh /mnt/us/kap/instalar.sh --quitar   quitar el arranque automático (los archivos quedan)
#   sh /mnt/us/kap/instalar.sh --revisar  solo mirar, sin cambiar nada
#
# Requisitos: Kindle con jailbreak (firmware 5.x, hard-float, probado en el PW4 5.18.1.1.1) y
# los archivos ya copiados: la carpeta kap en /mnt/us/kap y los lanzadores en /mnt/us/documents.
# La app puede ser la de KOReader (kap.sh + app/), KAP Native (native/, sin KOReader) o las dos.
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
    --remove | --quitar) MODO="quitar" ;;
    --check | --revisar) MODO="revisar" ;;
    "" | --install | --instalar) ;;
    *) echo "usage: sh $0 [--remove | --check]"; exit 2 ;;
esac
CONF_ORIGEN="${DIR}/sistema/kapd.conf"
CONF="/etc/upstart/kapd.conf"
ERRORES=0
AVISOS=0

: >"$LOG"
decir() { echo "$*"; echo "$*" >>"$LOG"; }
bien() { decir "  ok:      $*"; }
aviso() { decir "  warning: $*"; AVISOS=$((AVISOS + 1)); }
error() { decir "  ERROR:   $*"; ERRORES=$((ERRORES + 1)); }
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

case "$MODO" in quitar) NOMBRE_MODO="remove" ;; revisar) NOMBRE_MODO="check" ;; *) NOMBRE_MODO="install" ;; esac
decir "KAP: $NOMBRE_MODO ($(date '+%Y-%m-%d %H:%M'), folder $DIR)"

# ---------------------------------------------------------------------------------------------
if [ "$MODO" = "quitar" ]; then
    detener_menu
    if pidof kap-menu.bin >/dev/null 2>&1; then error "kap-menu is still running"
    else bien "kap-menu stopped (menu taps go back to the Kindle)"; fi
    detener_kapd
    if pidof kapd.bin >/dev/null 2>&1; then error "kapd is still running"
    else bien "kapd stopped (the music stops)"; fi
    if [ -f "$CONF" ]; then
        abrir_sistema
        rm -f "$CONF" && bien "removed $CONF: KAP no longer starts at power on" || error "could not delete $CONF"
        cerrar_sistema
    else
        bien "autostart was not installed"
    fi
    decir "Done. The files are still in $DIR and in /mnt/us/documents (the KAP launchers and"
    decir "KAP Installer.sh): delete them over USB if you no longer want KAP. Your music is not touched."
    exit $ERRORES
fi

# ---------------------------------------------------------------------------------------------
decir "1. The Kindle"
[ "$(uname -m)" = "armv7l" ] && bien "ARMv7 processor" || error "$(uname -m) processor: KAP is for ARMv7 Kindles (PW4 and similar)"
[ -f /etc/prettyversion.txt ] && bien "$(head -n 1 /etc/prettyversion.txt | sed 's/ (.*//')"
for p in lipc-set-prop lipc-get-prop lipc-wait-event gst-launch-0.10 dbus-send; do
    command -v $p >/dev/null 2>&1 || error "$p is missing from the system"
done
gst-inspect-0.10 mixersink >/dev/null 2>&1 && bien "sound: GStreamer 0.10 with mixersink (Bluetooth)" \
    || error "GStreamer mixersink is missing: this Kindle lacks the audio path KAP uses"
if command -v fbset >/dev/null 2>&1 && fbset 2>/dev/null | grep -q '"1072x1448'; then
    bien "1072x1448 screen (KAP in the dropdown menu works)"
else
    aviso "screen is not 1072x1448: KAP in the dropdown menu is only made for the PW4"
fi
decir "2. KAP files"
# lo común: kapd, el menú desplegable y los decodificadores (sin ellos no hay KAP)
for f in bin/kapd bin/kap-mp3dec bin/kap-aacdec bin/kap-play.sh bin/kap-radio.sh bin/kap-menu \
    kap-menu.sh emisoras-sugeridas.txt sistema/kapd.conf; do
    [ -f "${DIR}/$f" ] || error "$DIR/$f is missing"
done
# la app de pantalla completa: la de KOReader (kap.sh + app/) o KAP Native (native/, sin
# KOReader). Vale cualquiera de las dos, o las dos; sin ninguna queda el menú desplegable.
APPS=0
if [ -f "${DIR}/kap.sh" ] && [ -f "${DIR}/app/kap_app.lua" ] && [ -f "${DIR}/app/bsh_arranque.lua" ]; then
    APPS=$((APPS + 1))
    bien "app: KAP on KOReader (kap.sh)"
    if [ -f /mnt/us/koreader/reader.lua ] && [ -f /mnt/us/koreader/luajit ]; then
        bien "KOReader in /mnt/us/koreader (needed by that app)"
    else
        aviso "KOReader is not in /mnt/us/koreader: the KOReader app will not open (KAP Native and the dropdown menu don't need it)"
    fi
fi
if [ -f "${DIR}/native/kap-native" ] && [ -f "${DIR}/native/kap-native.sh" ]; then
    APPS=$((APPS + 1))
    bien "app: KAP Native (native/, no KOReader needed)"
fi
[ $APPS -gt 0 ] || aviso "no full-screen app found (kap.sh + app/, or native/): only the dropdown menu will control KAP"
# el lanzador de la biblioteca: qué abre
for f in "KAP.sh" "KAP Native.sh"; do
    l="/mnt/us/documents/$f"
    [ -f "$l" ] || continue
    if grep -q 'native/kap-native.sh' "$l"; then
        [ -f "${DIR}/native/kap-native.sh" ] && bien "launcher $l (opens KAP Native)" || aviso "launcher $l opens KAP Native, but $DIR/native is missing"
    elif grep -q 'kap/kap.sh' "$l"; then
        [ -f "${DIR}/kap.sh" ] && bien "launcher $l (opens the KOReader app)" || aviso "launcher $l opens the KOReader app, but $DIR/kap.sh is missing"
    fi
done
[ -f /mnt/us/documents/KAP.sh ] || [ -f "/mnt/us/documents/KAP Native.sh" ] \
    || aviso "no KAP launcher in /mnt/us/documents (copy KAP.sh or KAP Native.sh over USB)"
if [ "$MODO" = "instalar" ]; then
    chmod +x "${DIR}"/bin/* "${DIR}"/*.sh 2>/dev/null
    [ -d "${DIR}/native" ] && chmod +x "${DIR}/native/kap-native" "${DIR}/native/kap-native.sh" 2>/dev/null
fi
[ -d /mnt/us/music ] || { [ "$MODO" = "instalar" ] && mkdir -p /mnt/us/music && bien "created /mnt/us/music (put your MP3s there)"; }
# la lista de emisoras es del usuario (la edita KAP): solo se crea si no está, con las marcadas «+»
if [ -f "${DIR}/emisoras.txt" ]; then
    bien "radio stations: $(grep -c '^[^#]' "${DIR}/emisoras.txt") in your list (kept)"
elif [ "$MODO" = "instalar" ]; then
    { echo "# KAP radio stations: name|info|url (one per line; # starts a comment)."
      echo "# Edited by KAP (Radio → Edit). Streams must be AAC or HE-AAC, over http or https."
      sed -n 's/^+//p' "${DIR}/emisoras-sugeridas.txt"; } >"${DIR}/emisoras.txt" \
        && bien "radio stations: created your list ($(grep -c '^[^#]' "${DIR}/emisoras.txt") suggested ones)"
fi
[ -d /mnt/us/music ] && bien "music in /mnt/us/music ($(find /mnt/us/music -iname '*.mp3' 2>/dev/null | wc -l) MP3)"

if [ $ERRORES -gt 0 ]; then
    decir "Nothing was installed: $ERRORES error(s). Details in $LOG"
    exit 1
fi

decir "3. Autostart ($CONF)"
if iguales "$CONF_ORIGEN" "$CONF"; then
    bien "already installed and up to date"
elif [ "$MODO" = "revisar" ]; then
    [ -f "$CONF" ] && aviso "installed but different from $CONF_ORIGEN" || aviso "not installed"
else
    abrir_sistema
    if cp "$CONF_ORIGEN" "$CONF" && chmod 644 "$CONF" && iguales "$CONF_ORIGEN" "$CONF"; then
        bien "installed: kapd will start when the Kindle powers on, and it will launch kap-menu"
    else
        error "could not copy to $CONF"
    fi
    cerrar_sistema
fi

decir "4. Services"
KAPD_CORRE=""; MENU_CORRE=""
pidof kapd.bin >/dev/null 2>&1 && KAPD_CORRE="si"
[ -f /var/tmp/kap-menu.pid ] && kill -0 "$(cat /var/tmp/kap-menu.pid)" 2>/dev/null && MENU_CORRE="si"
if [ "$MODO" = "revisar" ]; then
    [ -n "$KAPD_CORRE" ] && bien "kapd is running" || aviso "kapd is not running"
    [ -n "$MENU_CORRE" ] && bien "kap-menu is running" || aviso "kap-menu is not running"
    iguales "${DIR}/bin/kapd" /var/tmp/kapd.bin || [ -z "$KAPD_CORRE" ] || aviso "kapd is running an older version"
    iguales "${DIR}/bin/kap-menu" /var/tmp/kap-menu.bin || [ -z "$MENU_CORRE" ] || aviso "kap-menu is running an older version"
else
    if [ -n "$MENU_CORRE" ] && ! iguales "${DIR}/bin/kap-menu" /var/tmp/kap-menu.bin; then
        detener_menu; MENU_CORRE=""; bien "kap-menu: new version, restarted"
    fi
    if [ -n "$KAPD_CORRE" ] && ! iguales "${DIR}/bin/kapd" /var/tmp/kapd.bin; then
        detener_kapd; KAPD_CORRE=""; bien "kapd: new version, restarted (paused)"
    fi
    if [ -z "$KAPD_CORRE" ]; then
        # lo mismo que hace el arranque: una copia en /var/tmp, en segundo plano (lanza kap-menu)
        cp "${DIR}/bin/kapd" /var/tmp/kapd.bin && chmod +x /var/tmp/kapd.bin && /var/tmp/kapd.bin -d "$DIR"
        sleep 2
        # (con la app KAP abierta, ella puede haberlo lanzado antes, como «kapd»: vale si responde)
        /var/tmp/kapd.bin -c status >/dev/null 2>&1 && bien "kapd started" || error "kapd did not start (see $DIR/kapd.log)"
    else
        bien "kapd was already running, up to date"
    fi
    if [ -z "$MENU_CORRE" ]; then
        # kapd lo lanza al arrancar; si kapd ya corría, hay que lanzarlo aquí (no se duplica)
        ("${DIR}/kap-menu.sh" </dev/null >/dev/null 2>&1 &)
        sleep 2
    fi
    [ -f /var/tmp/kap-menu.pid ] && kill -0 "$(cat /var/tmp/kap-menu.pid)" 2>/dev/null \
        && bien "kap-menu started (open the dropdown menu)" || aviso "kap-menu is not running (see /var/tmp/kap-menu.log)"
fi

if [ $ERRORES -gt 0 ]; then
    decir "Finished with $ERRORES error(s) and $AVISOS warning(s). Details in $LOG"
    exit 1
fi
decir "Done ($AVISOS warning(s)). Open KAP from the library or the dropdown menu."
exit 0
