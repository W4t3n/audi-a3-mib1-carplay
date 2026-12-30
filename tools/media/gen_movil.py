#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Video H.264 parecido a la pantalla de un movil con un mapa (diseno propio), para probar `espejo` sin movil.
   gen_movil.py <salida.h264> <ancho> <alto> [segundos=4] [girar=0|90|180|270] [kbps=3000]
Perfil High, una referencia, sin imagenes B y QP de 16 para arriba, como lo manda un iPhone (con QP < 12 el
chip de la MMI estropea bloques, ronda 15). Necesita Pillow y ffmpeg."""
import math, subprocess, sys
from PIL import Image, ImageDraw, ImageFont

def fuente(n):
    for f in ('DejaVuSans-Bold.ttf', '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'):
        try: return ImageFont.truetype(f, n)
        except OSError: pass
    return ImageFont.load_default()

def main():
    sal, w, h = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    seg = int(sys.argv[4]) if len(sys.argv) > 4 else 4
    gira = int(sys.argv[5]) if len(sys.argv) > 5 else 0
    kbps = int(sys.argv[6]) if len(sys.argv) > 6 else 3000
    lado = int(math.hypot(w, h)) + 8
    m = Image.new('RGB', (lado * 2, lado * 3), (236, 239, 228)); d = ImageDraw.Draw(m)        # el "mapa", mas grande que la pantalla
    paso = max(60, min(w, h) // 5); g = max(4, paso // 9)
    for k in range(0, lado * 3, paso):
        d.line([(0, k), (lado * 2, k + paso)], fill=(255, 255, 255), width=g * 2)
        d.line([(k, 0), (k - paso, lado * 3)], fill=(255, 255, 255), width=g * 2)
        d.text((k % (lado * 2), (k * 7) % (lado * 3)), 'Calle %d' % (k // paso), fill=(110, 110, 110), font=fuente(max(12, paso // 5)))
    for k in range(0, lado * 3, paso * 4):
        d.line([(0, k + paso), (lado * 2, k)], fill=(255, 206, 84), width=g * 3)
        d.rectangle([k % lado, k, k % lado + paso * 2, k + paso], fill=(190, 224, 170))
    f1, f2 = fuente(max(16, min(w, h) // 12)), fuente(max(12, min(w, h) // 18))
    n = seg * 30; b = bytearray(); W = H = 0
    for i in range(n):
        y = int((lado * 3 - h) * (1 - i / n)); x = int((lado * 2 - w) / 2 + math.sin(i / n * 2 * math.pi) * paso)
        p = m.crop((x, y, x + w, y + h)); q = ImageDraw.Draw(p); r = min(w, h) // 22
        q.line([(w // 2, h), (w // 2, h // 2), (w // 2 + w // 4, h // 6)], fill=(66, 133, 244), width=g * 3)
        q.polygon([(w // 2, h // 2 - r * 2), (w // 2 + r, h // 2 + r), (w // 2, h // 2 + r // 2), (w // 2 - r, h // 2 + r)], fill=(20, 90, 220), outline='white')
        a = min(w, h) // 5
        q.rectangle([8, 8, w - 8, 8 + a], fill=(20, 110, 70)); q.text((20, 12), 'MAPA DE PRUEBA', fill='white', font=f1)
        q.text((20, 14 + a // 2), 'gira en %d m' % (400 - i * 400 // n), fill=(210, 240, 220), font=f2)
        if gira: p = p.rotate(-gira, expand=True)
        W, H = p.size; b += p.tobytes()
    subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (W, H), '-r', '30', '-i', '-',
        '-vf', 'scale=out_color_matrix=bt709:out_range=pc', '-pix_fmt', 'yuv420p', '-color_range', 'pc', '-colorspace', 'bt709', '-c:v', 'libx264', '-profile:v', 'high',
        '-bf', '0', '-refs', '1', '-weightp', '0', '-qmin', '16', '-g', '120', '-threads', '1', '-slices', '1', '-b:v', '%dk' % kbps, '-maxrate', '%dk' % (kbps * 2), '-bufsize', '%dk' % kbps, sal], input=bytes(b), check=True)
    print(sal, W, H, n, 'imagenes')

main()
