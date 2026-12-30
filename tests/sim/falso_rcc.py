# SPDX-License-Identifier: GPL-3.0-or-later
# El RCC con dos clientes a la vez: el agente 506 pide dsi.generalvehiclestates (ayuda de aparcamiento) y lo atiende este
# programa; a los demas los pasa tal cual a falso_mibroot.py, en <puerto>+1 (si esta).
# Uso: falso_rcc.py <puerto> [segundos hasta meter marcha atras] [segundos con ella] [caso: normal|sin_servicio|corta]
import socket, struct, sys, threading, time, uuid
P = int(sys.argv[1]); T1 = float(sys.argv[2]) if len(sys.argv) > 2 else 6; T2 = float(sys.argv[3]) if len(sys.argv) > 3 else 3
caso = sys.argv[4] if len(sys.argv) > 4 else 'normal'
SRV = uuid.UUID('b42dbadf-a9fa-5690-a989-ecb909b18555').bytes
RSP = uuid.UUID('be2f0709-0d19-5602-8c96-36664db9baa5').bytes
def di(t): print('coche:', t, flush=True)
def lee(c, n):
    b = b''
    while len(b) < n:
        x = c.recv(n - len(b))
        if not x: raise EOFError
        b += x
    return b
def recibe(c): return lee(c, struct.unpack('!I', lee(c, 4))[0])
def manda(c, m): c.sendall(struct.pack('!I', len(m)) + m)
def exige(que, m, bien):
    if m != bien: di('CLIENTE MAL en %s: %s' % (que, m.hex())); raise EOFError
def coche(c, prim):
    try:
        exige('INIT', prim, struct.pack('!BBHH', 0, 5, 506, 1))
        manda(c, struct.pack('!BHBH', 1, 400, 1, 7)); exige('SET_FEATURE', recibe(c), b'\x02\x01')
        exige('CREATE', recibe(c), struct.pack('!BHH', 12, 506, 1) + SRV + struct.pack('!I', 0) + RSP + struct.pack('!IH', (0x8000 | 506) << 16 | 1, 0x1001))
        if caso == 'sin_servicio': manda(c, b'\x0b\0\1'); di('no doy el servicio'); time.sleep(1); return
        manda(c, struct.pack('!BHHH', 13, 1, 0x3456, 9)); exige('ALIVE', recibe(c), struct.pack('!BH', 7, 0x3456))
        exige('setNotification(6)', recibe(c), struct.pack('!BHHI', 6, 0x3456, 6, 6))
        def ap(v, val): manda(c, struct.pack('!BHHBi', 6, 0x1001, 7, v, val))
        ap(0, 0x82); ap(1, 0x82)                       # sin valor todavia: no hacer caso
        ap(0, 0x81); time.sleep(T1)
        ap(1, 1); di('marcha atras'); time.sleep(T2)
        if caso == 'corta': di('corto con ella metida'); c.close(); return
        ap(0, 1); di('fuera'); di('CLIENTE BIEN')
        while True: di('CLIENTE MAL, habla: ' + recibe(c).hex())
    except (EOFError, OSError): pass
def pasa(a, b):
    try:
        while True:
            d = a.recv(4096)
            if not d: break
            b.sendall(d)
    except OSError: pass
    for x in (a, b):
        try: x.shutdown(2)
        except OSError: pass
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(('127.0.0.1', P)); s.listen(5)
def nuevo(c):
    try:
        prim = recibe(c)
        if struct.unpack('!H', prim[2:4])[0] == 506: coche(c, prim); return
        b = socket.create_connection(('127.0.0.1', P + 1)); manda(b, prim)
        threading.Thread(target=pasa, args=(b, c), daemon=True).start(); pasa(c, b)
    except (EOFError, OSError, struct.error): c.close()
while True:
    c, _ = s.accept(); threading.Thread(target=nuevo, args=(c,), daemon=True).start()
