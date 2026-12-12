"""Arma el paquete de instalación de KAP: pw4/salida/KAP-<fecha>.zip

    python -X utf8 pw4/empaquetar.py

El zip tiene lo que se copia al Kindle por USB, con la misma estructura que su unidad:
    kap/          → /mnt/us/kap        (programas, app, emisoras, instalar.sh, sistema/kapd.conf)
    documents/    → /mnt/us/documents  (KAP.sh, KAP Installer.sh)
    INSTALAR.md   las instrucciones (INSTALL.md en inglés)
En el repositorio arma además KAP-Native-<fecha>.zip (la app con LVGL, opcional; ver nativo()).
Antes, compilar lo que haya cambiado (ver INSTALAR.md, «Compilar desde el código»).
"""
import datetime
import sys
import hashlib
import os
import zipfile

AQUI = os.path.dirname(os.path.abspath(__file__))
SALIDA = os.path.join(AQUI, "salida")
LANZADORES = ["KAP.sh", "KAP Installer.sh"]
# la versión: la fecha de hoy, o la que se pase con --version 2026.12.12b. La etiqueta del release
# en GitHub tiene que ser «v» + esta versión: actualizar.sh compara las dos.
VERSION = sys.argv[sys.argv.index("--version") + 1] if "--version" in sys.argv else datetime.date.today().strftime("%Y.%m.%d")
FECHA = VERSION.replace(".", "-")
# lo que no puede faltar (si falta, el paquete no se arma)
NECESARIOS = ["bin/kapd", "bin/kap-menu", "bin/kap-mp3dec", "bin/kap-aacdec",
              "bin/kap-play.sh", "bin/kap-radio.sh", "kap.sh", "kap-menu.sh",
              "instalar.sh", "actualizar.sh", "emisoras-sugeridas.txt", "sistema/kapd.conf", "app/kap_app.lua", "app/bsh_arranque.lua"]
# lo que se genera en el Kindle y no debe viajar
IGNORAR = (".log", ".estado", ".old", ".anterior", ".pyc")
# lo del usuario en el Kindle: su lista de emisoras y su idioma (una actualización no los pisa)
DEL_USUARIO = {"kap/emisoras.txt", "kap/lang", "kap/listas", "kap/cache"}


def main():
    kap = os.path.join(AQUI, "kap")
    faltan = [f for f in NECESARIOS if not os.path.isfile(os.path.join(kap, f))]
    faltan += [f for f in LANZADORES if not os.path.isfile(os.path.join(AQUI, "documents", f))]
    if faltan:
        raise SystemExit("faltan: " + ", ".join(faltan))
    os.makedirs(SALIDA, exist_ok=True)
    destino = os.path.join(SALIDA, "KAP-%s.zip" % FECHA)
    lista = []
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED) as z:
        for raiz, _, archivos in os.walk(kap):
            for a in sorted(archivos):
                if a.endswith(IGNORAR):
                    continue
                ruta = os.path.join(raiz, a)
                rel = os.path.relpath(ruta, AQUI).replace(os.sep, "/")
                if rel in DEL_USUARIO or any(rel.startswith(d + "/") for d in DEL_USUARIO):
                    continue
                info = zipfile.ZipInfo.from_file(ruta, rel)
                # ejecutables: los programas y los .sh (por si se descomprime en Linux)
                if rel.startswith("kap/bin/") or rel.endswith(".sh"):
                    info.external_attr = 0o755 << 16
                with open(ruta, "rb") as f:
                    datos = f.read()
                z.writestr(info, datos, zipfile.ZIP_DEFLATED)
                lista.append((rel, len(datos), hashlib.md5(datos).hexdigest()))
        # la versión instalada (actualizar.sh la compara con la última de GitHub)
        z.writestr("kap/VERSION", VERSION + "\n")
        lista.append(("kap/VERSION", len(VERSION) + 1, hashlib.md5((VERSION + "\n").encode()).hexdigest()))
        for a in LANZADORES:
            ruta = os.path.join(AQUI, "documents", a)
            z.write(ruta, "documents/" + a)
            with open(ruta, "rb") as f:
                datos = f.read()
            lista.append(("documents/" + a, len(datos), hashlib.md5(datos).hexdigest()))
        z.write(os.path.join(AQUI, "INSTALAR.md"), "INSTALAR.md")
        z.write(os.path.join(AQUI, "INSTALL.md"), "INSTALL.md")
        # para comprobar en el Kindle: cd /mnt/us && md5sum -c MD5SUMS (las rutas son las del zip)
        z.writestr("MD5SUMS", "".join("%s  %s\n" % (m, r) for r, _, m in lista))
    for r, n, _ in lista:
        print("%9d  %s" % (n, r))
    print(destino, os.path.getsize(destino), "bytes,", len(lista), "archivos")
    print("versión %s: la etiqueta del release debe ser v%s" % (VERSION, VERSION))
    nativo()


def nativo():
    """KAP-Native-<fecha>.zip: la app con LVGL (kap-native/install), aparte porque es opcional.
    kap/native/ → /mnt/us/kap/native, documents/KAP Native.sh → /mnt/us/documents. Solo en el
    repositorio, donde está kap-native/."""
    base = os.path.join(AQUI, "kap-native")
    ins = os.path.join(base, "install")
    if not os.path.isdir(ins):
        return
    for f in ("kap/native/kap-native", "kap/native/kap-native.sh", "documents/KAP Native.sh"):
        if not os.path.isfile(os.path.join(ins, f)):
            raise SystemExit("KAP Native: falta " + f)
    destino = os.path.join(SALIDA, "KAP-Native-%s.zip" % FECHA)
    lista = []
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED) as z:
        for raiz, _, archivos in os.walk(ins):
            for a in sorted(archivos):
                ruta = os.path.join(raiz, a)
                rel = os.path.relpath(ruta, ins).replace(os.sep, "/")
                info = zipfile.ZipInfo.from_file(ruta, rel)
                if rel == "kap/native/kap-native" or rel.endswith(".sh"):
                    info.external_attr = 0o755 << 16
                with open(ruta, "rb") as f:
                    datos = f.read()
                z.writestr(info, datos, zipfile.ZIP_DEFLATED)
                lista.append((rel, len(datos), hashlib.md5(datos).hexdigest()))
        z.write(os.path.join(base, "README.md"), "README-KAP-Native.md")
        z.write(os.path.join(base, "README.es.md"), "README-KAP-Native.es.md")
        z.writestr("MD5SUMS", "".join("%s  %s\n" % (m, r) for r, _, m in lista))
    for r, n, _ in lista:
        print("%9d  %s" % (n, r))
    print(destino, os.path.getsize(destino), "bytes,", len(lista), "archivos")


if __name__ == "__main__":
    main()
