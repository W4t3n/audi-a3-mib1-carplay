#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Revisa que los scripts de la MMI no usen construcciones que su ksh (QNX 6.5, antiguo) no admite.
"bash -n" no basta: el 22-12-2026 un `case` dentro de $( ) corto un script en el coche.
Uso: revisa_ksh.py script.sh..."""
import re, sys

def sustituciones(t):
    """textos dentro de $( ... ), saltando $(( ... )) y comillas simples"""
    i = 0
    while True:
        i = t.find('$(', i)
        if i < 0: return
        if t.startswith('$((', i): i += 3; continue
        n, j, c = 1, i + 2, None
        while j < len(t) and n:
            x = t[j]
            if c: c = None if x == c else c
            elif x in '\'"': c = x
            elif x == '(': n += 1
            elif x == ')': n -= 1
            j += 1
        yield i, t[i + 2:j - 1]
        i += 2

MALOS = [(r'\[\[', '[[ ]]'), (r'<<<', '<<<'), (r'&>', '&>'), (r'\blocal\b', 'local'), (r'^\s*function\b', 'function'),
         (r"\$'", "$'...'"), (r'\$\{\w+//', '${x//}'), (r'\$\{\w+:\d', '${x:n:m}'), (r'\w+=\(', 'arrays'), (r'\+=', '+='),
         (r'\bsource\b', 'source'), (r'`', 'comilla invertida'), (r'\{\d+\.\.\d+\}', '{1..n}'), (r'\bpipefail\b', 'pipefail')]
mal = 0
for f in sys.argv[1:]:
    crudo = open(f, encoding='utf-8').read()
    if '\r' in crudo: print(f'{f}: tiene finales de linea de Windows'); mal = 1
    t = '\n'.join('' if l.lstrip().startswith('#') else l for l in crudo.split('\n'))
    for i, dentro in sustituciones(t):
        if re.search(r'\bcase\b|\bwhile\b|\bif\b|\bfor\b', dentro) or '\n' in dentro:
            print(f'{f}:{t.count(chr(10), 0, i) + 1}: estructura de control dentro de $( )'); mal = 1
    for n, l in enumerate(t.split('\n'), 1):
        for r, q in MALOS:
            if re.search(r, l): print(f'{f}:{n}: {q}'); mal = 1
print('FALLO' if mal else 'ok'); sys.exit(mal)
