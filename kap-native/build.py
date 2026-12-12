"""Build KAP Native (the LVGL version of the KAP app) for ARMv7 hard-float Kindles.

    python build.py --lvgl path/to/lvgl-9.6.0 [--zig path/to/zig]

Needs:
  - Zig 0.17 or newer (it brings the C compiler and musl for the Kindle): https://ziglang.org
  - LVGL 9.6.0 sources: https://github.com/lvgl/lvgl/releases/tag/v9.6.0 (not included here)

Compiles LVGL's .c files in parallel (objects in build/, reused when unchanged), links them with
the KAP Native sources in src/ into one static binary, and writes it to
install/kap/native/kap-native together with the fonts and the Wi-Fi page.
"""
import argparse
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "src")
OBJ = os.path.join(HERE, "build")
OUT = os.path.join(HERE, "install", "kap", "native")

SOURCES = ["main.c", "kindle_pantalla.c", "teclado_kindle.c", "kap_boceto.c", "kap_canciones.c",
           "kap_radio.c", "kap_mas.c", "kap_portada.c", "kap_wifi.c", "kap_idioma.c", "kap_dialogo.c"]
TARGET = ["-target", "arm-linux-musleabihf", "-mcpu=cortex_a9"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lvgl", default=os.environ.get("LVGL_DIR", os.path.join(HERE, "lvgl-9.6.0")))
    ap.add_argument("--zig", default=os.environ.get("ZIG", "zig"))
    a = ap.parse_args()
    lvgl = os.path.abspath(a.lvgl)
    if not os.path.exists(os.path.join(lvgl, "lvgl.h")):
        sys.exit(f"LVGL not found in {lvgl} (use --lvgl)")
    cflags = TARGET + ["-O2", "-DLV_CONF_INCLUDE_SIMPLE", "-I", SRC, "-I", lvgl]

    files = [os.path.join(r, f) for r, _, fs in os.walk(os.path.join(lvgl, "src")) for f in fs
             if f.endswith(".c")]
    os.makedirs(OBJ, exist_ok=True)
    conf_time = os.path.getmtime(os.path.join(SRC, "lv_conf.h"))

    def one(c):
        o = os.path.join(OBJ, os.path.relpath(c, lvgl).replace(os.sep, "__")[:-2] + ".o")
        if os.path.exists(o) and os.path.getmtime(o) > max(os.path.getmtime(c), conf_time):
            return o, None
        r = subprocess.run([a.zig, "cc", *cflags, "-Wno-everything", "-c", c, "-o", o],
                           capture_output=True, text=True)
        return o, (r.stderr if r.returncode else None)

    print(f"LVGL: {len(files)} files")
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as p:
        results = list(p.map(one, files))
    errors = [e for _, e in results if e]
    if errors:
        print("\n".join(errors[:5]))
        sys.exit(f"{len(errors)} LVGL files did not compile")
    lib = os.path.join(OBJ, "liblvgl.a")
    if os.path.exists(lib):
        os.remove(lib)
    listing = os.path.join(OBJ, "objects.txt")
    with open(listing, "w") as f:
        f.write("\n".join('"' + o.replace("\\", "/") + '"' for o, _ in results))
    subprocess.run([a.zig, "ar", "rcs", lib, "@" + listing], check=True)

    os.makedirs(OUT, exist_ok=True)
    binary = os.path.join(OUT, "kap-native")
    subprocess.run([a.zig, "cc", *cflags, "-Wall", "-DKAPBOCETO", "-DMINUTOS_INACTIVO=15",
                    "-static", "-s", "-o", binary, *[os.path.join(SRC, s) for s in SOURCES],
                    lib, "-lm"], check=True)
    for f in ("kap_wifi.html",):
        shutil.copy(os.path.join(SRC, f), os.path.join(OUT, f))
    print(f"kap-native: {os.path.getsize(binary) // 1024} KB -> {OUT}")


if __name__ == "__main__":
    main()
