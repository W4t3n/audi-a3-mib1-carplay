#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""El canal de gestion de un iPhone de mentira: multiplexor (lado del movil) y lockdownd con "Confiar".
Hecho aparte de src/pareja y con otra criptografia (OpenSSL), para que un fallo no se tape con otro igual.
Uso: falso_lockdown.py <puerto> <carpeta> [modo]     <puerto>: canal de gestion; <puerto>+1: "1"/"0" segun haya confianza
modos: normal | niega | bloqueado | olvida (no reconoce la primera sesion) | sordo (no contesta a la primera)
       | corta (cuelga mientras espera al usuario) | trozos (paquetes de pocos bytes)
Escribe en la salida que ha pasado; "MAL: ..." si el programa hace algo que un iPhone no aceptaria."""
import base64, datetime, os, plistlib, socket, ssl, struct, sys, threading, time
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa

P, DIR, MODO = int(sys.argv[1]), sys.argv[2], (sys.argv[3] if len(sys.argv) > 3 else "normal")
os.makedirs(DIR, exist_ok=True)
def di(*a): print(*a, flush=True)
def mal(t): di("MAL:", t); os._exit(1)

CLAVE = os.path.join(DIR, "movil.pem"); CONF = os.path.join(DIR, "confia.plist")
if not os.path.exists(CLAVE):
    k = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    open(CLAVE, "wb").write(k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.TraditionalOpenSSL, serialization.NoEncryption()))
k_movil = serialization.load_pem_private_key(open(CLAVE, "rb").read(), None)
PUB = k_movil.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.PKCS1)
confiados = plistlib.load(open(CONF, "rb")) if os.path.exists(CONF) else {}
marcas = []; sesion = [0]; veces = {"pair": 0, "version": 0, "sesion": 0}

def avisa(v):
    sesion[0] = v
    for m in list(marcas):
        try: m.sendall(b"1" if v else b"0")
        except OSError: marcas.remove(m)

def comprueba(r):
    raiz, host, movil = (x509.load_pem_x509_certificate(r[c]) for c in ("RootCertificate", "HostCertificate", "DeviceCertificate"))
    ahora = datetime.datetime.now(datetime.timezone.utc)
    for n, c in (("raiz", raiz), ("host", host), ("movil", movil)):
        if c.version != x509.Version.v3 or c.serial_number != 1 or list(c.subject) or list(c.issuer): mal("campos del certificado " + n)
        if not c.not_valid_before_utc < ahora < c.not_valid_after_utc: mal("certificado caducado " + n)
        raiz.public_key().verify(c.signature, c.tbs_certificate_bytes, padding.PKCS1v15(), c.signature_hash_algorithm)
        bc = c.extensions.get_extension_for_class(x509.BasicConstraints)
        if bc.value.ca != (n == "raiz"): mal("CA en " + n)
        if n != "raiz":
            ku = c.extensions.get_extension_for_class(x509.KeyUsage).value
            if not (ku.digital_signature and ku.key_encipherment) or ku.key_cert_sign: mal("uso de clave " + n)
    if movil.public_key().public_numbers() != k_movil.public_key().public_numbers(): mal("el certificado del movil no lleva su clave")
    if any("Private" in c for c in r): mal("manda una clave privada")
    if len(r["HostID"]) != 36 or len(r["SystemBUID"]) != 36: mal("identificadores")

class Conexion:
    """una conexion del multiplexor; la atiende un hilo con lockdownd"""
    def __init__(s, mux, sport, dport, seq):
        s.mux, s.suyo, s.mio, s.ack, s.seq = mux, sport, dport, (seq + 1) & 0xffffffff, 5000
        s.ent, s.cv, s.viva, s.visto = b"", threading.Condition(), True, 5000
    def tcp(s, que, d=b""):
        s.mux.manda(6, struct.pack("!HHIIBBHHH", s.mio, s.suyo, s.seq & 0xffffffff, s.ack, 0x50, que, 256, 0, 0) + d); s.seq += len(d)
    def llega(s, seq, ack, que, d):
        with s.cv:
            if que & 4: s.viva = False
            elif d:
                if seq != s.ack: mal(f"numero de secuencia {seq} en vez de {s.ack}")
                s.ack = (s.ack + len(d)) & 0xffffffff; s.ent += d
            if ack > s.seq: mal("confirma datos que no se han mandado")
            s.cv.notify_all()
        if d: s.tcp(16)
    def lee(s, n):
        with s.cv:
            while len(s.ent) < n:
                if not s.viva: raise EOFError
                s.cv.wait(0.5)
            r, s.ent = s.ent[:n], s.ent[n:]; return r
    def trozo(s):
        with s.cv:
            while not s.ent:
                if not s.viva: raise EOFError
                s.cv.wait(0.5)
            r, s.ent = s.ent, b""; return r
    def escribe(s, d):
        t = 37 if MODO == "trozos" else 1200
        for i in range(0, len(d), t): s.tcp(16, d[i:i + t])
    def atiende(s):
        try: s.lockdown()
        except EOFError: pass
        except OSError: pass
        if s.mux.con is s: avisa(0)
    def lockdown(s):
        tls = None
        def pide():
            if not tls: n = struct.unpack("!I", s.lee(4))[0]; return s.lee(n)
            b = b""
            while len(b) < 4 or len(b) < 4 + struct.unpack("!I", b[:4])[0]:
                try: b += tls.read(65536)
                except ssl.SSLWantReadError: ent.write(s.trozo())
            return b[4:]
        def da(r):
            d = plistlib.dumps(r); d = struct.pack("!I", len(d)) + d
            if tls: tls.write(d); s.escribe(sal.read())
            else: s.escribe(d)
        while True:
            q = plistlib.loads(pide()); que = q["Request"]; r = {"Request": que}
            if q.get("Label") != "mib1-carplay": mal("sin Label")
            if que == "GetValue":
                v = {"ProductVersion": "26.7.1", "PasswordProtected": False, "TrustedHostAttached": bool(tls), "HostAttached": True,
                     "DevicePublicKey": PUB, "WiFiAddress": "00:11:22:33:44:55"}.get(q["Key"])
                r.update({"Key": q["Key"], "Value": v} if v is not None else {"Error": "MissingValue"}); da(r)
            elif que == "Pair":
                if tls: mal("Pair dentro de una sesion")
                comprueba(q["PairRecord"]); veces["pair"] += 1; n = veces["pair"]
                if q.get("ProtocolVersion") != "2": mal("ProtocolVersion")
                if MODO == "corta" and n == 2: di("cuelga a mitad"); s.tcp(4); s.viva = False; return
                if MODO == "bloqueado" and n < 3: r["Error"] = "PasswordProtected"
                elif n < 5: r["Error"] = "PairingDialogResponsePending"
                elif MODO == "niega": r["Error"] = "UserDeniedPairing"
                else:
                    confiados[q["PairRecord"]["HostID"]] = {c: q["PairRecord"][c] for c in ("RootCertificate", "HostCertificate", "DeviceCertificate", "SystemBUID")}
                    plistlib.dump(confiados, open(CONF, "wb")); r["EscrowBag"] = os.urandom(32); di("CONFIAR pulsado")
                da(r)
            elif que == "StartSession":
                veces["sesion"] += 1
                c = confiados.get(q["HostID"])
                if MODO == "olvida" and veces["sesion"] == 1: confiados.clear(); c = None
                if not c or c["SystemBUID"] != q["SystemBUID"]: r["Error"] = "InvalidHostID"; da(r); continue
                r.update(SessionID="ABC", EnableSessionSSL=True); da(r)
                x = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); f = os.path.join(DIR, "tls.pem")
                open(f, "wb").write(c["DeviceCertificate"] + open(CLAVE, "rb").read()); x.load_cert_chain(f)
                x.verify_mode = ssl.CERT_REQUIRED; x.load_verify_locations(cadata=c["HostCertificate"].decode())   # sin nombres, OpenSSL no puede subir hasta la raiz
                ent, sal = ssl.MemoryBIO(), ssl.MemoryBIO(); t = x.wrap_bio(ent, sal, server_side=True)
                while True:
                    try: t.do_handshake(); break
                    except ssl.SSLWantReadError: s.escribe(sal.read()); ent.write(s.trozo())
                    except ssl.SSLError as e: s.escribe(sal.read()); mal("TLS: " + str(e))
                if t.getpeercert(True) != ssl.PEM_cert_to_DER_cert(c["HostCertificate"].decode()): mal("presenta otro certificado")
                s.escribe(sal.read()); tls = t; di("SESION SEGURA", t.version(), t.cipher()[0]); avisa(1)
            elif que == "StartService":
                if not tls: mal("StartService sin sesion")
                r["Error"] = "InvalidService"; da(r)
            else: mal("peticion " + que)

class Mux:
    def __init__(s, c): s.c, s.v, s.tx, s.rx, s.con, s.cerrojo = c, 0, 0, 0, None, threading.Lock()
    def manda(s, proto, d):
        with s.cerrojo:
            if s.v < 2: h = struct.pack("!II", proto, 8 + len(d))
            else: h = struct.pack("!IIIHH", proto, 16 + len(d), 0xfaceface, s.tx & 0xffff, s.rx & 0xffff); s.tx += 1
            t = h + d
            if MODO == "trozos":
                for i in range(0, len(t), 11): s.c.sendall(t[i:i + 11]); time.sleep(0.0002)
            else: s.c.sendall(t)
    def vive(s):
        b = b""
        while True:
            try: d = s.c.recv(65536)
            except OSError: d = b""
            if not d: break
            b += d
            while len(b) >= 8:
                proto, l = struct.unpack("!II", b[:8]); c = 16 if s.v >= 2 else 8
                if l < c or l > 65536: mal(f"cabecera {proto} {l}")
                if len(b) < l: break
                q, b = b[:l], b[l:]
                if c == 16:
                    mg, tx, rx = struct.unpack("!IHH", q[8:16])
                    if mg != 0xfeedface: mal("marca")
                    s.rx = tx
                q = q[c:]
                if proto == 0:
                    if s.v: mal("VERSION dos veces en la misma configuracion")
                    if struct.unpack("!III", q) != (2, 0, 0): mal("version")
                    veces["version"] += 1
                    if MODO == "sordo" and veces["version"] == 1: di("no contesta a VERSION"); continue
                    s.manda(0, struct.pack("!III", 2, 0, 0)); s.v = 2
                elif proto == 2:
                    if q != b"\x07" or tx or rx != 0xffff: mal("SETUP")
                elif proto == 6:
                    sp, dp, seq, ack, o, f, w, _, _ = struct.unpack("!HHIIBBHHH", q[:20]); d = q[(o >> 4) * 4:]
                    if f == 2:
                        if dp != 62078: mal("puerto")
                        s.con = Conexion(s, sp, dp, seq); s.con.tcp(18); s.con.seq += 1
                        threading.Thread(target=s.con.atiende, daemon=True).start()
                    elif s.con and s.con.suyo == sp: s.con.llega(seq, ack, f, d)
                else: mal(f"protocolo {proto}")
        if s.con:
            with s.con.cv: s.con.viva = False; s.con.cv.notify_all()
        avisa(0)

def oye(p):
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("127.0.0.1", p)); s.listen(5); return s
a, b = oye(P), oye(P + 1)
def de_marcas():
    while True: c, _ = b.accept(); marcas.append(c)
threading.Thread(target=de_marcas, daemon=True).start()
di("listo")
while True:
    c, _ = a.accept(); threading.Thread(target=Mux(c).vive, daemon=True).start()
