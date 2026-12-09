"""Arma kap-menu (KAP dentro del menú desplegable del Kindle) para los Kindle hard-float (PW4) con Zig.

    python nativo/kapmenu/armar.py
      → nativo/kapmenu/letras.h   (Noto Sans, OFL, rasterizadas con Pillow)
      → pw4/kap/bin/kap-menu      (el binario; en el repositorio de KAP: kap/bin/kap-menu)
Sin las fuentes Noto (KAP_NOTO o koreader_2510/fonts/noto) usa el letras.h que ya está.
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

BINARIO = os.path.join(KAP, "bin", "kap-menu")

NOTO = os.environ.get("KAP_NOTO") or os.path.join(RAIZ, "koreader_2510", "fonts", "noto")
# Latin-1 imprimible y unos pocos más: … • —  (índices 191, 192, 193 en el C)
CODIGOS = list(range(32, 127)) + list(range(160, 256)) + [0x2026, 0x2022, 0x2014]
PAD = 2  # margen izquierdo de cada glifo (algunos asoman a la izquierda del origen)


def letra_c(nombre, ttf, puntos):
    """Fuente proporcional con suavizado: por glifo, su mapa de alfa (ancho propio) y su avance."""
    from PIL import Image, ImageDraw, ImageFont
    f = ImageFont.truetype(os.path.join(NOTO, ttf), puntos)
    asc, desc = f.getmetrics()
    h = asc + desc
    datos, offs, anchos, avances = bytearray(), [], [], []
    for cp in CODIGOS:
        ch = chr(cp)
        adv = int(round(f.getlength(ch)))
        l, t, r, b = f.getbbox(ch, anchor="ls")
        w = max(adv, r) + PAD + 1
        img = Image.new("L", (w, h), 0)
        ImageDraw.Draw(img).text((PAD, asc), ch, font=f, fill=255, anchor="ls")
        offs.append(len(datos))
        anchos.append(w)
        avances.append(adv)
        datos += img.tobytes()
    def lista(xs):
        return ",".join(str(x) for x in xs)
    lineas = [f"/* {nombre}: {ttf} {puntos} px, alto {h} */",
              f"static const unsigned char {nombre}_datos[{len(datos)}] = {{"]
    for i in range(0, len(datos), 40):
        lineas.append(",".join(str(b) for b in datos[i:i + 40]) + ",")
    lineas.append("};")
    lineas.append(f"static const unsigned int {nombre}_off[] = {{{lista(offs)}}};")
    lineas.append(f"static const unsigned char {nombre}_w[] = {{{lista(anchos)}}};")
    lineas.append(f"static const unsigned char {nombre}_adv[] = {{{lista(avances)}}};")
    lineas.append(f"static const Letra {nombre.upper()} = {{ {h}, {nombre}_off, {nombre}_w, {nombre}_adv, {nombre}_datos }};")
    return "\n".join(lineas)


def generar_letras():
    partes = [
        "/* Generado por nativo/kapmenu/armar.py. No editar a mano. */",
        "/* Glifos de Noto Sans (SIL Open Font License 1.1), rasterizados con Pillow. */",
        f"#define LETRA_PAD {PAD}",
        "typedef struct { int h; const unsigned int *off; const unsigned char *w, *adv, *datos; } Letra;",
        letra_c("l_texto", "NotoSans-Regular.ttf", 30),
        letra_c("l_negrita", "NotoSans-Bold.ttf", 30),
        letra_c("l_chico", "NotoSans-Regular.ttf", 24),
    ]
    with open(os.path.join(AQUI, "letras.h"), "w", encoding="ascii", newline="\n") as s:
        s.write("\n\n".join(partes) + "\n")
    print("letras.h", os.path.getsize(os.path.join(AQUI, "letras.h")), "bytes")


def compilar():
    orden = [ZIG, "cc", "-target", "arm-linux-musleabihf", "-mcpu=cortex_a9",
             "-static", "-O2", "-s", "-Wall", "-Wextra", "-o", BINARIO, os.path.join(AQUI, "kapmenu.c")]
    print(" ".join(orden))
    subprocess.run(orden, check=True)
    print(BINARIO, os.path.getsize(BINARIO), "bytes")


if __name__ == "__main__":
    if os.path.isdir(NOTO):
        generar_letras()
    else:
        print("sin las fuentes Noto en", NOTO, "- se usa el letras.h que ya está")
    compilar()
