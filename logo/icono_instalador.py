"""Icono y lanzador «KAP Installer» de la biblioteca del Kindle (documents/KAP Installer.sh).

El mismo estilo que el de KAP (icono_lanzador.py): cuadrado negro redondeado, ahora con una flecha
que baja a una bandeja (instalar), y debajo «KAP» e «I N S T A L L E R». PNG de 1 bit 1024 x 1536
dentro de la línea «# Icon: data:image/png;base64,…». Se dibuja al doble y se reduce.

    python pw4/logo/icono_instalador.py            (desde la carpeta del proyecto)
Escribe pw4/documents/KAP Installer.sh y pw4/logo/icono_instalador.png (para verlo).
"""
import base64, io, os
from PIL import Image, ImageDraw, ImageFont

RAIZ = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
AQUI = os.path.dirname(os.path.abspath(__file__))
# Noto Sans Bold (OFL): la variable KAP_NOTO o las fuentes de KOReader del proyecto
NOTO = os.environ.get("KAP_NOTO") or RAIZ + "/koreader_2510/fonts/noto"
NOMBRE = "KAP"
SUBTITULO = "I N S T A L L E R"
LETRA = NOTO + "/NotoSans-Bold.ttf"

# El cuerpo del lanzador: corre /mnt/us/kap/instalar.sh y dice el resultado con eips (ASCII).
CUERPO = """# DontUseFBInk

# Instala o actualiza KAP (ver /mnt/us/kap/instalar.sh). Se puede tocar las veces que haga falta.
# El resultado completo queda en /mnt/us/kap/instalar.log
eips -c >/dev/null 2>&1
eips 2 10 "Instalando KAP..." >/dev/null 2>&1
if [ -f /mnt/us/kap/instalar.sh ]; then
    sh /mnt/us/kap/instalar.sh >/dev/null 2>&1
    rc=$?
else
    rc=9
fi
eips -c >/dev/null 2>&1
case $rc in
0) eips 2 10 "KAP instalado." >/dev/null 2>&1
   eips 2 12 "Abre KAP o el menu desplegable." >/dev/null 2>&1 ;;
9) eips 2 10 "Falta la carpeta /mnt/us/kap" >/dev/null 2>&1
   eips 2 12 "Copiala por USB y vuelve a tocar." >/dev/null 2>&1 ;;
*) eips 2 10 "KAP: hubo errores." >/dev/null 2>&1
   eips 2 12 "Detalle: kap/instalar.log (por USB)" >/dev/null 2>&1 ;;
esac
sleep 5
lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home >/dev/null 2>&1
exit 0
"""


def dibujar():
    k = 2
    w, h = 1024 * k, 1536 * k
    img = Image.new("L", (w, h), 255)
    d = ImageDraw.Draw(img)
    s = 520 / 120 * k                 # 120 unidades -> 520 px, como el logo de KAP
    ox, oy = (w - 120 * s) / 2, 280 * k

    def P(x, y): return (ox + x * s, oy + y * s)

    d.rounded_rectangle([P(0, 0), P(120, 120)], radius=26 * s, fill=0)
    # la flecha que baja: asta y punta
    d.rounded_rectangle([P(53, 20), P(67, 62)], radius=3 * s, fill=255)
    d.polygon([P(36, 56), P(84, 56), P(60, 82)], fill=255)
    # la bandeja: U abierta arriba, de trazo grueso con esquinas redondeadas
    g = 9
    d.rounded_rectangle([P(24, 70), P(24 + g, 100)], radius=g / 2 * s, fill=255)
    d.rounded_rectangle([P(96 - g, 70), P(96, 100)], radius=g / 2 * s, fill=255)
    d.rounded_rectangle([P(24, 100 - g), P(96, 100)], radius=g / 2 * s, fill=255)

    f = ImageFont.truetype(LETRA, 200 * k)
    d.text(((w - d.textlength(NOMBRE, font=f)) / 2, 920 * k), NOMBRE, font=f, fill=0)
    f2 = ImageFont.truetype(LETRA, 60 * k)
    d.text(((w - d.textlength(SUBTITULO, font=f2)) / 2, 1200 * k), SUBTITULO, font=f2, fill=0)
    img = img.resize((w // k, h // k), Image.LANCZOS).point(lambda v: 255 if v > 128 else 0)
    return img.convert("1")


def main():
    img = dibujar()
    img.save(os.path.join(AQUI, "icono_instalador.png"), optimize=True)
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    b64 = base64.b64encode(buf.getvalue()).decode("ascii")
    sh = ("#!/bin/sh\n# Name: KAP Installer\n# Author: KAP\n# Icon: data:image/png;base64," + b64
          + "\n" + CUERPO)
    destino = os.path.join(os.path.dirname(AQUI), "documents", "KAP Installer.sh")
    with open(destino, "w", encoding="ascii", newline="\n") as f:
        f.write(sh)
    print("KAP Installer.sh:", len(sh), "bytes; icono", img.size)


if __name__ == "__main__":
    main()
