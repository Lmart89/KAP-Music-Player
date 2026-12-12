#!/bin/sh
# Actualiza KAP desde la última versión publicada en GitHub. Se puede correr las veces que haga falta.
#
#   sh /mnt/us/kap/actualizar.sh            buscar y, si hay una versión más nueva, instalarla
#   sh /mnt/us/kap/actualizar.sh --check    solo buscar (no descarga nada)
#   sh /mnt/us/kap/actualizar.sh --force    instalar la última aunque no sea más nueva
#
# Qué hace:
#  1. Pregunta a la API de GitHub cuál es la última versión (la etiqueta vAAAA.MM.DD[letra]) y la
#     compara con kap/VERSION (si no existe, la versión local es «0»: cualquiera es más nueva).
#  2. Descarga con curl los paquetes de esa versión: KAP-<fecha>.zip y, si KAP Native está
#     instalada (kap/native), también KAP-Native-<fecha>.zip. Comprueba sus MD5SUMS.
#  3. Guarda en kap/anterior.tgz los archivos que va a reemplazar (para volver atrás a mano).
#  4. Copia solo las partes que ya están instaladas: lo común siempre (kapd, kap-menu, los
#     decodificadores, emisoras sugeridas, instalar.sh…); la app de KOReader (app/, kap.sh) solo
#     si está; KAP Native solo si está. No toca lo del usuario (emisoras.txt, listas, idioma,
#     logos, ajustes) ni los lanzadores de la biblioteca (salvo «KAP Installer.sh», si está).
#  5. Corre instalar.sh, que reinicia kapd y kap-menu si cambiaron, y anota la versión.
#
# Salida: 0 actualizado · 10 ya al día · 11 hay una más nueva (con --check) · 20 sin conexión o
# GitHub no respondió · 21 la descarga o la comprobación fallaron · 22 la instalación falló.
# Registro: /mnt/us/kap/actualizar.log

REPO="Lmart89/KAP-Music-Player"
API="https://api.github.com/repos/${REPO}/releases/latest"

# Este script se reemplaza a sí mismo al actualizar: se corre desde una copia en /var/tmp, porque
# sh lee el archivo a medida que avanza.
if [ -z "$KAP_ACT_COPIA" ]; then
    DIR="$(cd "$(dirname "$0")" && pwd)"
    cp "$0" /var/tmp/kap-actualizar.sh || exit 22
    KAP_ACT_COPIA=1 KAP_DIR_ACT="$DIR" exec sh /var/tmp/kap-actualizar.sh "$@"
fi
DIR="$KAP_DIR_ACT"
RAIZ="$(dirname "$DIR")"              # /mnt/us (los paquetes traen kap/… y documents/…)
LOG="${DIR}/actualizar.log"
TMP="${RAIZ}/kap-actualizacion.tmp"
MODO="instalar"
case "$1" in
    --check | --revisar) MODO="revisar" ;;
    --force | --forzar) MODO="forzar" ;;
    "") ;;
    *) echo "usage: sh $0 [--check | --force]"; exit 2 ;;
esac

: >"$LOG"
decir() { echo "$*"; echo "$*" >>"$LOG"; }
fin() { rm -rf "$TMP" /var/tmp/kap-release.json; rm -f /var/tmp/kap-actualizar.sh; exit "$1"; }

decir "KAP update ($(date '+%Y-%m-%d %H:%M'))"
LOCAL="$(cat "${DIR}/VERSION" 2>/dev/null | tr -d ' \r\n')"
[ -n "$LOCAL" ] || LOCAL="0"
decir "  installed: ${LOCAL}"

# 1. La última versión publicada
if ! curl -fsS -m 30 -H "Accept: application/vnd.github+json" -o /var/tmp/kap-release.json "$API"; then
    decir "  could not reach GitHub (is Wi-Fi on?)"
    fin 20
fi
ETIQUETA="$(grep -o '"tag_name": *"[^"]*"' /var/tmp/kap-release.json | head -n 1 | sed 's/.*"\([^"]*\)"$/\1/')"
NUEVA="${ETIQUETA#v}"
URLS="$(grep -o '"browser_download_url": *"[^"]*"' /var/tmp/kap-release.json | sed 's/.*"\(https:[^"]*\)"$/\1/')"
URL_KAP="$(echo "$URLS" | grep '/KAP-[0-9][^/]*\.zip$' | head -n 1)"
URL_NATIVE="$(echo "$URLS" | grep '/KAP-Native-[^/]*\.zip$' | head -n 1)"
if [ -z "$NUEVA" ] || [ -z "$URL_KAP" ]; then
    decir "  GitHub's answer has no version or no KAP package"
    fin 20
fi
decir "  latest:    ${NUEVA}"

# ¿Es más nueva? Las versiones son fechas (2026.12.09b < 2026.12.10): basta el orden de texto
MAYOR="$(printf '%s\n%s\n' "$LOCAL" "$NUEVA" | sort | tail -n 1)"
if [ "$NUEVA" = "$LOCAL" ] || [ "$MAYOR" != "$NUEVA" ]; then
    if [ "$MODO" != "forzar" ]; then
        decir "KAP is up to date."
        fin 10
    fi
fi
if [ "$MODO" = "revisar" ]; then
    decir "A newer version is available: ${NUEVA}"
    fin 11
fi

# 2. Descargar y comprobar
CON_NATIVE=""
[ -d "${DIR}/native" ] && [ -n "$URL_NATIVE" ] && CON_NATIVE="si"
rm -rf "$TMP"
mkdir -p "$TMP/kap" "$TMP/native" || fin 21
bajar() {   # url carpeta
    decir "  downloading $(basename "$1")"
    curl -fsSL -m 600 --retry 2 -o "$2/paquete.zip" "$1" || { decir "  download failed"; return 1; }
    (cd "$2" && unzip -oq paquete.zip && rm -f paquete.zip) || { decir "  could not unzip"; return 1; }
    if ! (cd "$2" && md5sum -c MD5SUMS >/dev/null 2>&1); then
        decir "  checksum mismatch: the download is damaged"
        return 1
    fi
    decir "  ok ($(wc -l <"$2/MD5SUMS") files checked)"
}
bajar "$URL_KAP" "$TMP/kap" || fin 21
if [ -n "$CON_NATIVE" ]; then bajar "$URL_NATIVE" "$TMP/native" || fin 21; fi

# 3 y 4. Qué se copia: de cada paquete, lo que dice su MD5SUMS, si esa parte está instalada
CON_APP=""
[ -d "${DIR}/app" ] && CON_APP="si"
: >"$TMP/lista"
elegir() {   # carpeta del paquete
    sed 's/^[0-9a-f]*  //' "$1/MD5SUMS" | while IFS= read -r rel; do
        case "$rel" in
            "documents/KAP Installer.sh") [ -f "${RAIZ}/${rel}" ] || continue ;;
            documents/*) continue ;;
            kap/app/* | kap/kap.sh) [ -n "$CON_APP" ] || continue ;;
            kap/native/*) [ -d "${DIR}/native" ] || continue ;;
        esac
        printf '%s\t%s\n' "$1" "$rel" >>"$TMP/lista"
    done
}
elegir "$TMP/kap"
[ -n "$CON_NATIVE" ] && elegir "$TMP/native"
decir "  $(wc -l <"$TMP/lista") files to install"

# respaldo de lo que se reemplaza
cut -f 2 "$TMP/lista" | while IFS= read -r rel; do
    [ -f "${RAIZ}/${rel}" ] && echo "$rel"
done >"$TMP/respaldo"
(cd "$RAIZ" && tar -czf "${DIR}/anterior.tgz" -T "$TMP/respaldo" 2>/dev/null) \
    && decir "  backup of the previous files: kap/anterior.tgz"

# copiar (rm y luego cp: un programa en uso, como el decodificador, sigue con el viejo)
FALLOS=0
while IFS="$(printf '\t')" read -r origen rel; do
    destino="${RAIZ}/${rel}"
    mkdir -p "$(dirname "$destino")"
    rm -f "$destino"
    cp "${origen}/${rel}" "$destino" || FALLOS=$((FALLOS + 1))
done <"$TMP/lista"
if [ $FALLOS -gt 0 ]; then
    decir "  ${FALLOS} file(s) could not be copied (the previous ones are in kap/anterior.tgz)"
    fin 22
fi

# 5. instalar.sh: permisos, arranque automático y reiniciar kapd/kap-menu si cambiaron
decir "  running instalar.sh"
if ! sh "${DIR}/instalar.sh" >/dev/null 2>&1; then
    decir "  instalar.sh reported errors (see kap/instalar.log)"
    fin 22
fi
echo "$NUEVA" >"${DIR}/VERSION"
decir "KAP updated to ${NUEVA}."
fin 0
