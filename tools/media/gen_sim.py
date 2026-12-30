#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Genera las pantallas del adaptador de mentira (src/mib1/adaptador_sim.c): un menu inventado de
# 8 botones y una pantalla por boton, ya codificadas en H.264. Diseno propio; no imita el de nadie.
# Uso: gen_sim.py <salida.sim> [base|high]        necesita Pillow y ffmpeg con libx264
# Formato .sim (little-endian): "MSIM", version, estados, imagenes por estado; tabla de
# (posicion, longitud) por imagen; datos. Cada imagen es una unidad de acceso Annex-B; la primera
# de cada estado es IDR con SPS y PPS, asi que se puede saltar a cualquier estado.
import math, struct, subprocess, sys
from PIL import Image, ImageDraw, ImageFont
W, H, N, FPS = 800, 480, 60, 30
APPS = [('Mapa', (52, 152, 110)), ('Musica', (196, 78, 92)), ('Llamadas', (64, 132, 196)), ('Mensajes', (206, 148, 52)),
        ('Radio', (128, 98, 190)), ('Agenda', (60, 160, 168)), ('Tiempo', (92, 120, 210)), ('Ajustes', (120, 128, 140))]
def fuente(t):
    for f in ('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf', '/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf', 'arialbd.ttf'):
        try: return ImageFont.truetype(f, t)
        except OSError: pass
    return ImageFont.load_default()
F16, F20, F44 = fuente(16), fuente(20), fuente(44)

def dibujo(d, i, x, y, s, c=(255, 255, 255)):
    """simbolo sencillo de cada boton, en un cuadro de lado s"""
    g = max(3, s // 14)
    if i == 0: d.polygon([(x + s * .5, y + s * .1), (x + s * .85, y + s * .9), (x + s * .5, y + s * .7), (x + s * .15, y + s * .9)], fill=c)
    elif i == 1:
        for k, h in enumerate((.4, .8, .55, .95, .3)): d.rectangle([x + s * (.12 + .17 * k), y + s * (1 - h), x + s * (.22 + .17 * k), y + s], fill=c)
    elif i == 2: d.arc([x + s * .1, y + s * .1, x + s * .9, y + s * .9], 30, 240, fill=c, width=g * 2)
    elif i == 3:
        d.rectangle([x + s * .08, y + s * .2, x + s * .92, y + s * .8], outline=c, width=g)
        d.line([x + s * .08, y + s * .2, x + s * .5, y + s * .55, x + s * .92, y + s * .2], fill=c, width=g)
    elif i == 4:
        for r in (.12, .28, .44): d.ellipse([x + s * (.5 - r), y + s * (.5 - r), x + s * (.5 + r), y + s * (.5 + r)], outline=c, width=g)
    elif i == 5:
        d.rectangle([x + s * .1, y + s * .15, x + s * .9, y + s * .9], outline=c, width=g); d.rectangle([x + s * .1, y + s * .15, x + s * .9, y + s * .35], fill=c)
    elif i == 6:
        d.ellipse([x + s * .3, y + s * .3, x + s * .7, y + s * .7], fill=c)
        for k in range(8):
            a = k * math.pi / 4; d.line([x + s * (.5 + .3 * math.cos(a)), y + s * (.5 + .3 * math.sin(a)), x + s * (.5 + .45 * math.cos(a)), y + s * (.5 + .45 * math.sin(a))], fill=c, width=g)
    else:
        for k, p in enumerate((.3, .7, .45)):
            yy = y + s * (.2 + .3 * k); d.line([x + s * .08, yy, x + s * .92, yy], fill=c, width=g); d.ellipse([x + s * p - g * 2, yy - g * 2, x + s * p + g * 2, yy + g * 2], fill=c)

def fondo(titulo):
    im = Image.new('RGB', (W, H)); d = ImageDraw.Draw(im)
    for y in range(H): d.line([0, y, W, y], fill=(16 + y // 40, 20 + y // 30, 34 + y // 16))
    d.text((30, 22), titulo, font=F20, fill=(210, 216, 228))
    return im, d

def estado(e):
    if e < 8:
        im, d = fondo('PRUEBA mib1-carplay  -  gira y pulsa')
        for i, (n, c) in enumerate(APPS):
            x, y = 62 + (i % 4) * 184, 92 + (i // 4) * 186
            if i == e: d.rounded_rectangle([x - 10, y - 10, x + 134, y + 134], 30, fill=(250, 250, 250))
            d.rounded_rectangle([x, y, x + 124, y + 124], 24, fill=c)
            dibujo(d, i, x + 32, y + 32, 60)
            w = d.textlength(n, font=F16); d.text((x + 62 - w / 2, y + 138), n, font=F16, fill=(255, 255, 255) if i == e else (150, 158, 176))
    else:
        n, c = APPS[e - 8]
        im, d = fondo('Pulsa la ruleta para volver')
        d.rounded_rectangle([60, 110, 300, 350], 40, fill=c); dibujo(d, e - 8, 120, 170, 120)
        d.text((350, 170), n, font=F44, fill=(255, 255, 255)); d.text((352, 236), 'Has entrado con la ruleta', font=F20, fill=(170, 178, 196))
        d.rounded_rectangle([350, 300, 740, 312], 6, fill=(60, 68, 88))
    return im

def cuadros(e):
    base = estado(e)
    for k in range(N):                                     # algo en marcha, para ver si va fluido
        im = base.copy(); d = ImageDraw.Draw(im); a = 2 * math.pi * k / N
        d.ellipse([738, 14, 778, 54], outline=(90, 100, 124), width=4)
        x, y = 758 + 18 * math.cos(a), 34 + 18 * math.sin(a); d.ellipse([x - 7, y - 7, x + 7, y + 7], fill=(255, 206, 84))
        if e >= 8:
            x = 356 + 378 * (.5 - .5 * math.cos(a)); d.ellipse([x - 13, 293, x + 13, 319], fill=(255, 255, 255))
        yield im.tobytes()

def imagenes(b):
    """parte un Annex-B en unidades de acceso (una rebanada por imagen)"""
    ini, p = [], b.find(b'\0\0\1')
    while p >= 0: ini.append(p - 1 if p and b[p - 1] == 0 else p); p = b.find(b'\0\0\1', p + 3)
    out, desde = [], 0
    for k, p in enumerate(ini):
        t = b[b.find(b'\0\0\1', p) + 3] & 31
        if t in (1, 5): fin = ini[k + 1] if k + 1 < len(ini) else len(b); out.append(b[desde:fin]); desde = fin
    return out

# qpmin=16: con calidad mas alta (QP < 12) el chip de la MMI estropea bloques (ronda 15). Un iPhone no baja de 16.
perfil = sys.argv[2] if len(sys.argv) > 2 else 'base'
x264 = f'keyint={N}:min-keyint={N}:scenecut=0:bframes=0:ref=1:weightp=0:threads=1:rc-lookahead=0:qpmin=16:repeat-headers=1:annexb=1'
todos = []
for e in range(16):
    r = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{W}x{H}', '-r', str(FPS), '-i', '-',
        '-c:v', 'libx264', '-profile:v', 'baseline' if perfil == 'base' else 'high', '-crf', '21', '-pix_fmt', 'yuv420p', '-x264-params', x264, '-f', 'h264', '-'],
        input=b''.join(cuadros(e)), stdout=subprocess.PIPE, check=True).stdout
    im = imagenes(r); assert len(im) == N and b''.join(im) == r, (e, len(im)); todos += im
pos, tabla = 16 + 8 * len(todos), b''
for i in todos: tabla += struct.pack('<II', pos, len(i)); pos += len(i)
open(sys.argv[1], 'wb').write(b'MSIM' + struct.pack('<III', 1, 16, N) + tabla + b''.join(todos))
print(sys.argv[1], perfil, pos, 'bytes, imagen mayor', max(map(len, todos)))
