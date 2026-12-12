#!/bin/sh
# Name: KAP Installer
# Author: KAP
# Icon: data:image/png;base64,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
# DontUseFBInk

# Updates KAP from GitHub when a newer version is published (kap/actualizar.sh), otherwise
# installs or repairs it from the files already on the Kindle (kap/instalar.sh).
# Safe to tap as many times as needed. Logs: kap/actualizar.log and kap/instalar.log
# en español si el Kindle está en español (eips solo pinta ASCII)
grep -q "^LANG=es" /var/local/system/locale 2>/dev/null && ES=1 || ES=""
msg() { [ -n "$ES" ] && echo "$2" || echo "$1"; }
linea() { eips 2 "$1" "$2" >/dev/null 2>&1; }
eips -c >/dev/null 2>&1
if [ ! -f /mnt/us/kap/instalar.sh ]; then
    linea 10 "$(msg "The /mnt/us/kap folder is missing" "Falta la carpeta /mnt/us/kap")"
    linea 12 "$(msg "Copy it over USB and tap again." "Copiala por USB y vuelve a tocar.")"
    sleep 5
    lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1
    exit 0
fi

# 1. ¿Hay una versión más nueva en GitHub? (necesita Wi-Fi)
act=10
if [ -f /mnt/us/kap/actualizar.sh ]; then
    linea 10 "$(msg "Checking for KAP updates..." "Buscando actualizaciones de KAP...")"
    sh /mnt/us/kap/actualizar.sh --check >/dev/null 2>&1
    act=$?
    if [ $act -eq 11 ]; then
        linea 12 "$(msg "Downloading and installing the new version..." "Descargando e instalando la version nueva...")"
        sh /mnt/us/kap/actualizar.sh >/dev/null 2>&1
        act=$?
    fi
fi
VERSION="$(cat /mnt/us/kap/VERSION 2>/dev/null)"

# 2. Sin novedades o sin conexión: instalar/reparar con lo que ya está en el Kindle
rc=0
case $act in
10 | 20)
    linea 14 "$(msg "Installing KAP..." "Instalando KAP...")"
    sh /mnt/us/kap/instalar.sh >/dev/null 2>&1
    rc=$? ;;
esac

eips -c >/dev/null 2>&1
if [ $act -eq 0 ]; then
    linea 10 "$(msg "KAP updated to $VERSION." "KAP actualizado a $VERSION.")"
    linea 12 "$(msg "Open KAP or the dropdown menu." "Abre KAP o el menu desplegable.")"
elif [ $act -eq 21 ] || [ $act -eq 22 ]; then
    linea 10 "$(msg "KAP: the update failed." "KAP: la actualizacion fallo.")"
    linea 12 "$(msg "Details: kap/actualizar.log (over USB)" "Detalle: kap/actualizar.log (por USB)")"
elif [ $rc -ne 0 ]; then
    linea 10 "$(msg "KAP: there were errors." "KAP: hubo errores.")"
    linea 12 "$(msg "Details: kap/instalar.log (over USB)" "Detalle: kap/instalar.log (por USB)")"
else
    if [ $act -eq 20 ]; then
        linea 10 "$(msg "No internet: could not check for updates." "Sin internet: no se buscaron actualizaciones.")"
    else
        linea 10 "$(msg "KAP is up to date${VERSION:+ ($VERSION)}." "KAP esta al dia${VERSION:+ ($VERSION)}.")"
    fi
    linea 12 "$(msg "KAP installed. Open KAP or the dropdown menu." "KAP instalado. Abre KAP o el menu desplegable.")"
fi
sleep 5
lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1
exit 0