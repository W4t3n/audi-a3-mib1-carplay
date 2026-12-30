# SPDX-License-Identifier: GPL-3.0-or-later
# Imita al RCC (MIBRoot, puerto 21400) para probar mmi_teclas en el PC: servicio dsi.keypanel.DSIKeyPanel.
# Uso: falso_mibroot.py <puerto> [caso] [agente] [revision] [epoca]     atiende UNA conexion y dice si el cliente se ha portado bien.
# Es estricto a proposito: cualquier mensaje que no este en la lista de permitidos es un FALLO, porque en
# el coche lo recibiria el proceso que lleva la radio, el sonido y los botones.
# Casos: normal, trozos (de 1 en 1 byte), solo_lista (no hace caso a setNotification(int)), mudo, cierra,
#        sin_servicio, rechaza, enorme, corta (cierra a mitad), ruido (mensajes desconocidos y ping),
#        espejo (3 s de espera; ampliar y mover la imagen con la ruleta)
#        carplay (3 s de espera y un paseo por el menu, con BACK mantenido para ir a Audi y volver)
import socket, struct, sys, time, uuid
caso = sys.argv[2] if len(sys.argv) > 2 else 'normal'
AG = int(sys.argv[3]) if len(sys.argv) > 3 else 503
REV = int(sys.argv[4]) if len(sys.argv) > 4 else 5
EP = int(sys.argv[5]) if len(sys.argv) > 5 else 1
SRV = uuid.UUID('beff9a63-a8c2-503f-8909-dd7157fda6dc').bytes
RSP = uuid.UUID('5ff7918a-abb4-545e-9661-bdbeef142ed1').bytes
STUB = 0x2345                                     # distinto de todo lo demas, para cazar confusiones
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', int(sys.argv[1]))); s.listen(1); s.settimeout(20)
c, _ = s.accept(); c.settimeout(20); c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

def manda(m):
    t = struct.pack('!I', len(m)) + m
    if caso == 'trozos':
        for x in t: c.sendall(bytes([x])); time.sleep(.0005)
    else: c.sendall(t)

def lee(n):
    b = b''
    while len(b) < n:
        x = c.recv(n - len(b))
        if not x: return None
        b += x
    return b

def recibe():
    h = lee(4)
    if h is None: return None
    n = struct.unpack('!I', h)[0]
    assert 0 < n < 1000, 'longitud absurda %d' % n
    return lee(n)

def fin(t): print('servidor:', t, flush=True); sys.exit(0)
def exige(que, m, bien):
    if m != bien: fin('CLIENTE MAL en %s: %s, esperaba %s' % (que, m and m.hex(), bien.hex()))

m = recibe()
if caso == 'otra_rev': c.close(); fin('CLIENTE BIEN, no me gusta su saludo: ' + m.hex())
exige('INIT', m, struct.pack('!BBHH', 0, REV, AG, EP))
if caso == 'mudo': fin('CLIENTE BIEN, se va' if recibe() is None else 'CLIENTE MAL: habla sin respuesta')
if caso == 'cierra': c.close(); fin('CLIENTE BIEN, cierro')
if caso == 'rechaza': manda(b'\x11'); fin('CLIENTE BIEN, se va' if recibe() is None else 'CLIENTE MAL')
if caso == 'enorme': c.sendall(b'\x7f\xff\xff\xff\x01'); fin('CLIENTE BIEN, se va' if recibe() is None else 'CLIENTE MAL')
manda(struct.pack('!BHBH', 1, 400, 1, 7))
exige('SET_FEATURE', recibe(), b'\x02\x01')
m = recibe()
if m is None: fin('CLIENTE BIEN, solo saludo')
exige('CREATE_RRSTUB', m, struct.pack('!BHH', 12, AG, 1) + SRV + struct.pack('!I', 0) + RSP + struct.pack('!IH', (0x8000 | AG) << 16 | 1, 0x1001))
if caso == 'sin_servicio': manda(b'\x0b\0\1'); fin('CLIENTE BIEN, se va' if recibe() is None else 'CLIENTE MAL')
manda(struct.pack('!BHHH', 13, 1, STUB, 9))
exige('PROXY_ALIVE', recibe(), struct.pack('!BH', 7, STUB))
manda(struct.pack('!BH', 7, 0x1001))
if caso == 'ruido':
    manda(b'\x0e'); manda(b'\x63abc'); manda(b'\x06\x10'); manda(struct.pack('!BHH', 6, 0x1001, 32) + b'\0' * 8)
    manda(struct.pack('!BHHi', 6, 0x1001, 19, 1)); manda(struct.pack('!BHH4i', 6, 0x7777, 19, 1, 16, 9, 1))

def llama(met, *a): manda(struct.pack('!BHH', 6, 0x1001, met) + struct.pack('!%di' % len(a), *a))
def inicial(a): llama(*((21, 1, 0, 0, 0x82) if a == 1 else (19, 1, 0, 0, 0x81)))

pedidos, pong, uno = set(), 0, struct.pack('!BHH', 6, STUB, 13)
c.settimeout(1.5)
try:
    while len(pedidos) < 2:
        m = recibe()
        if m is None: fin('CLIENTE BIEN, solo servicio')
        if m == b'\x0e' and caso == 'ruido': pong += 1; continue
        if m[:5] == uno and len(m) == 9 and struct.unpack('!i', m[5:])[0] in (1, 2):
            if caso == 'solo_lista': continue
            a = struct.unpack('!i', m[5:])[0]; pedidos.add(a); inicial(a)
        elif m == struct.pack('!BHHB3I', 6, STUB, 12, 0, 2, 1, 2): pedidos = {1, 2}; inicial(1); inicial(2)
        else: fin('CLIENTE MAL: mensaje no permitido ' + m.hex())
except socket.timeout:
    c.settimeout(20)
    if recibe() is not None: fin('CLIENTE MAL: mensaje tardio')
    fin('CLIENTE BIEN, no le doy avisos' if caso == 'solo_lista' else 'CLIENTE BIEN, solo servicio')
c.settimeout(20)
def giro(n, mando=16): llama(19, 1, mando, n, 1); time.sleep(.05)
def tecla(k, *est):
    for e in est: llama(21, 1, k, e, 1); time.sleep(.05)
if caso == 'carplay':
    def sin_prisa(n, mando=16): giro(n, mando); time.sleep(.2)
    time.sleep(3)
    for _ in range(5): sin_prisa(1)                        # mapa -> agenda
    tecla(16, 1, 0); time.sleep(.6); tecla(13, 1, 0); time.sleep(.4)      # entrar y volver
    sin_prisa(-1); sin_prisa(-2)                           # radio, llamadas
    tecla(13, 1); time.sleep(1.3); tecla(13, 0); time.sleep(1)            # BACK mantenido: Audi (la MMI no manda el 3)
    sin_prisa(1); sin_prisa(1)                             # estos son para Audi
    tecla(13, 1); time.sleep(1.3); tecla(13, 0); time.sleep(2)            # BACK mantenido: CarPlay
    sin_prisa(1); tecla(16, 1, 0)                          # mensajes, entrar
    fin('CLIENTE BIEN, paseo terminado' if recibe() is None else 'CLIENTE MAL')
if caso == 'espejo':                                       # ampliar, mover a los lados, arriba y abajo, y volver
    time.sleep(3)
    for _ in range(8): giro(1); time.sleep(.1)
    time.sleep(1); tecla(16, 1, 0); time.sleep(.3)
    for _ in range(3): giro(1); time.sleep(.1)
    time.sleep(1); tecla(16, 1, 0); time.sleep(.3)
    for _ in range(3): giro(1); time.sleep(.1)
    time.sleep(1); tecla(13, 1, 0); time.sleep(1)
    fin('CLIENTE BIEN, paseo terminado' if recibe() is None else 'CLIENTE MAL')
for _ in range(5): giro(1)
if caso == 'corta': c.close(); fin('CLIENTE BIEN, corto a mitad')
for _ in range(3): giro(-1)
giro(-2)
tecla(16, 1, 0); tecla(16, 1, 0); tecla(16, 2, 0)          # la tercera llega como "doble"
tecla(16, 0)                                               # soltar suelto: no debe llegar a CarPlay
giro(3, 17); tecla(13, 1, 0); tecla(78, 1, 3, 0)           # volumen, BACK, MENU largo
m = recibe()
while m == b'\x0e' and caso == 'ruido': pong += 1; m = recibe()
if caso == 'ruido' and pong != 1: fin('CLIENTE MAL: no contesta al ping')
fin('CLIENTE BIEN, todo servido' if m is None else 'CLIENTE MAL: mensaje de mas ' + m.hex())
