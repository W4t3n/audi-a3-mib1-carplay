#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Los mensajes que espejo ensena en la pantalla del coche (alli no hay con que escribir letras).
Genera src/mib1/carteles.h: imagenes de 800x480 en blanco y negro, comprimidas por tramos.
Uso: gen_carteles.py <salida.h> [carpeta para verlos en PNG]"""
import sys
from PIL import Image, ImageDraw, ImageFont
F = "/usr/share/fonts/truetype/dejavu/DejaVuSans%s.ttf"
def letra(t, b=False): return ImageFont.truetype(F % ("-Bold" if b else ""), t)
C = [
 ("C_LISTO", "Listo", ["Enchufa el iPhone con el cable", "y desbloquéalo."],
  ["Mantén pulsado BACK: ir a Audi y volver al iPhone", "Ruleta: girar amplía; pulsar cambia a mover"]),
 ("C_CONECTA", "Conectando con el iPhone", ["Un momento…"], []),
 ("C_CONFIA", "Mira el iPhone", ["Pulsa «Confiar»", "y pon tu código."], []),
 ("C_DESBLOQUEA", "Desbloquea el iPhone", [], []),
 ("C_ENCHUFA", "El iPhone no responde", ["Desenchúfalo y vuelve a enchufarlo."], []),
 ("C_REINICIA", "El iPhone no responde", ["Reinícialo y vuelve a enchufarlo."], []),
 ("C_NEGADO", "El iPhone no confía en el coche", ["Desenchúfalo, vuelve a enchufarlo", "y pulsa «Confiar»."], []),
]
sal = ["/* SPDX-License-Identifier: GPL-3.0-or-later -- hecho por tools/media/gen_carteles.py: no tocar a mano */",
       "/* tramos alternos negro/blanco de 800x480; un tramo de 255 sigue en el siguiente */", "enum { C_NADA"]
sal[-1] += "".join(", " + c[0] for c in C) + ", C_TOTAL };"
for n, tit, lin, pie in C:
    im = Image.new("L", (800, 480), 0); d = ImageDraw.Draw(im); y = 150 if lin or pie else 200
    d.text((400, y), tit, 255, letra(42, True), "ms"); y += 70
    for t in lin: d.text((400, y), t, 255, letra(32), "ms"); y += 46
    y = 380
    for t in pie: d.text((400, y), t, 255, letra(21), "ms"); y += 34
    im = im.point(lambda v: 255 if v > 110 else 0)
    if len(sys.argv) > 2: im.save(f"{sys.argv[2]}/{n}.png")
    r, v, k = [], 0, 0
    for p in im.tobytes():
        if (p > 0) == v: k += 1; continue
        while k >= 255: r.append(255); k -= 255
        r.append(k); v = p > 0; k = 1
    while k >= 255: r.append(255); k -= 255
    r.append(k)
    t = ",".join(map(str, r))
    sal.append(f"static const unsigned char {n}_D[] = {{{t}}};")
    print(n, len(r), "bytes")
sal.append("static const struct { const unsigned char *d; unsigned n; } CARTEL[C_TOTAL] = { { 0, 0 }" + "".join(f", {{ {c[0]}_D, sizeof {c[0]}_D }}" for c in C) + " };")
open(sys.argv[1], "w").write("\n".join(sal) + "\n")
