"""Compila kapd (el servicio de audio de KAP) para los Kindle hard-float (PW4…) con Zig.

    python nativo/kapd/armar.py      → pw4/kap/bin/kapd (en el repositorio de KAP: kap/bin/kapd)
"""
import glob
import os
import shutil
import subprocess

AQUI = os.path.dirname(os.path.abspath(__file__))
RAIZ = os.path.dirname(os.path.dirname(AQUI))


def _buscar_zig():
    """Zig 0.17: la variable ZIG, el PATH o ~/tools/zig-*/zig(.exe)."""
    z = os.environ.get("ZIG") or shutil.which("zig")
    if not z:
        c = sorted(glob.glob(os.path.join(os.path.expanduser("~"), "tools", "zig-*", "zig*")))
        z = c[-1] if c else "zig"
    return z


ZIG = _buscar_zig()
# la carpeta que se instala en el Kindle: pw4/kap en el proyecto, kap/ en el repositorio de KAP
KAP = next((d for d in (os.path.join(RAIZ, "pw4", "kap"), os.path.join(RAIZ, "kap")) if os.path.isdir(d)),
           os.path.join(RAIZ, "kap"))
DESTINO = os.path.join(KAP, "bin", "kapd")


def main():
    orden = [ZIG, "cc", "-target", "arm-linux-musleabihf", "-mcpu=cortex_a9",
             "-static", "-O2", "-s", "-Wall", "-Wextra", "-o", DESTINO, os.path.join(AQUI, "kapd.c")]
    print(" ".join(orden))
    subprocess.run(orden, check=True)
    print(DESTINO, os.path.getsize(DESTINO), "bytes")


if __name__ == "__main__":
    main()
