"""Icono del lanzador de la biblioteca del Kindle (documents/KAP.sh): el logo «nota y ondas»
(kap-logo.svg, 120 x 120) con el nombre debajo, en PNG de 1 bit 1024 x 1536 dentro de la línea
«# Icon: data:image/png;base64,…» del script. Se dibuja al doble y se reduce (curvas suaves).

    python pw4/logo/icono_lanzador.py            (desde la carpeta del proyecto)
Escribe pw4/documents/KAP.sh y pw4/logo/icono_lanzador.png (para verlo).
"""
import base64, io, math, os, sys
from PIL import Image, ImageDraw, ImageFont

RAIZ = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
AQUI = os.path.dirname(os.path.abspath(__file__))
# Noto Sans Bold (OFL): la variable KAP_NOTO o las fuentes de KOReader del proyecto
NOTO = os.environ.get("KAP_NOTO") or RAIZ + "/koreader_2510/fonts/noto"
NOMBRE = "KAP"
SUBTITULO = "M Ú S I C A   Y   R A D I O"


def dibujar():
    k = 2
    w, h = 1024 * k, 1536 * k
    img = Image.new("L", (w, h), 255)
    d = ImageDraw.Draw(img)
    s = 520 / 120 * k                 # 120 unidades del SVG -> 520 px
    ox, oy = (w - 120 * s) / 2, 280 * k

    def P(x, y): return (ox + x * s, oy + y * s)

    def trazo(puntos, ancho):
        # círculos muy juntos a lo largo del camino: trazo liso y extremos redondeados
        # (las uniones de ImageDraw.line dejan muescas en las curvas)
        pts = [P(x, y) for x, y in puntos]
        r = ancho * s / 2
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            n = max(1, int(math.hypot(x1 - x0, y1 - y0) / 2))
            for i in range(n + 1):
                x, y = x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n
                d.ellipse([x - r, y - r, x + r, y + r], fill=255)

    # el cuadrado negro redondeado
    d.rounded_rectangle([P(0, 0), P(120, 120)], radius=26 * s, fill=0)
    # la cabeza de la nota: elipse 14 x 11 girada -20°
    cx, cy, a = 42, 82, math.radians(-20)
    elipse = [(cx + 14 * math.cos(t) * math.cos(a) - 11 * math.sin(t) * math.sin(a),
               cy + 14 * math.cos(t) * math.sin(a) + 11 * math.sin(t) * math.cos(a))
              for t in (i * 2 * math.pi / 120 for i in range(120))]
    d.polygon([P(x, y) for x, y in elipse], fill=255)
    # la plica y la bandera (Q 74 34 -> 72 56)
    d.rectangle([P(50, 28), P(57, 82)], fill=255)
    bandera = [((1 - t) ** 2 * 53 + 2 * (1 - t) * t * 74 + t * t * 72,
                (1 - t) ** 2 * 30 + 2 * (1 - t) * t * 34 + t * t * 56) for t in (i / 40 for i in range(41))]
    trazo(bandera, 7)
    # las dos ondas: arcos entre (x, 62 ± media) con su radio, abombados a la derecha
    for x, r, media, ancho in ((84, 18, 14, 6), (95, 30, 24, 6)):
        c = x - math.sqrt(r * r - media * media)
        a0 = math.atan2(-media, x - c)
        arco = [(c + r * math.cos(t), 62 + r * math.sin(t))
                for t in (a0 + (-2 * a0) * i / 60 for i in range(61))]
        trazo(arco, ancho)

    # el nombre y lo que es
    f = ImageFont.truetype(NOTO + "/NotoSans-Bold.ttf", 200 * k)
    d.text(((w - d.textlength(NOMBRE, font=f)) / 2, 920 * k), NOMBRE, font=f, fill=0)
    f2 = ImageFont.truetype(NOTO + "/NotoSans-Bold.ttf", 52 * k)
    d.text(((w - d.textlength(SUBTITULO, font=f2)) / 2, 1200 * k), SUBTITULO, font=f2, fill=0)
    img = img.resize((w // k, h // k), Image.LANCZOS).point(lambda v: 255 if v > 128 else 0)
    return img.convert("1")


def main():
    img = dibujar()
    img.save(os.path.join(AQUI, "icono_lanzador.png"), optimize=True)
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    b64 = base64.b64encode(buf.getvalue()).decode("ascii")
    sh = ("#!/bin/sh\n# Name: KAP\n# Author: KAP\n# Icon: data:image/png;base64," + b64
          + "\n# DontUseFBInk\n\n/mnt/us/kap/kap.sh --kual --asap\n")
    with open(os.path.join(os.path.dirname(AQUI), "documents", "KAP.sh"), "w", encoding="ascii", newline="\n") as f:
        f.write(sh)
    print("KAP.sh:", len(sh), "bytes; icono", img.size)


if __name__ == "__main__":
    main()
