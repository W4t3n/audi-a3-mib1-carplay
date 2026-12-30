"""iPhone simulado para tests/airplay/banco.c. SPDX-License-Identifier: GPL-3.0-only
De nbt-android-auto (scripts/carplay_test.py, Copyright (C) 2026 Valentin Radu), adaptado a mib1-carplay: firma MFi
P-256, 800x480, imagenes grandes y conexion a traves del puente del banco. uso: iphone_airplay.py banco carpeta"""
import hashlib
import os
import plistlib
import subprocess
import socket
import struct
import sys
import time

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from cryptography.hazmat.primitives.hashes import SHA256, SHA512
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

N = int("FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DDEF9519B3CD"
        "3A431B302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7EDEE386BFB5A899FA5AE9F"
        "24117C4B1FE649286651ECE45B3DC2007CB8A163BF0598DA48361C55D39A69163FA8FD24CF5F83655D23DCA3AD961C62F35620855"
        "2BB9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3BE39E772C180E86039B2783A2EC07A28FB5C55DF"
        "06F4C52C9DE2BCBF6955817183995497CEA956AE515D2261898FA051015728E5A8AAAC42DAD33170D04507A33A85521ABDF1CBA64E"
        "CFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98"
        "A0864D87602733EC86A64521F2B18177B200CBBE117577A615D6C770988C0BAD946E208E24FA074E5AB3143DB5BFCE0FD108E4B82D"
        "120A93AD2CAFFFFFFFFFFFFFFFF", 16)
G = 5
NB = 384


def H(*parts):
    h = hashlib.sha512()
    for p in parts:
        h.update(p)
    return h.digest()


def pad(x):
    return x.to_bytes(NB, "big")


def tob(x):
    return x.to_bytes((x.bit_length() + 7) // 8 or 1, "big")


def hkdf(ikm, salt, info, n=32):
    return HKDF(SHA512(), n, salt.encode(), info.encode()).derive(ikm)


def nonce_label(label):
    return b"\0" * 4 + label.encode()


def nonce_counter(c):
    return b"\0" * 4 + struct.pack("<Q", c)


def tlv(*items):
    out = b""
    for t, v in items:
        if not v:
            out += bytes([t, 0])
        while v:
            out += bytes([t, min(255, len(v))]) + v[:255]
            v = v[255:]
    return out


def untlv(b):
    out, i, last, lastlen = {}, 0, None, 0
    while i + 2 <= len(b):
        t, l = b[i], b[i + 1]
        v = b[i + 2:i + 2 + l]
        if t == last and lastlen == 255:
            out[t] += v
        else:
            out[t] = v
        last, lastlen = t, l
        i += 2 + l
    return out


class Cipher2:
    def __init__(self, read_key, write_key):
        self.r, self.w = ChaCha20Poly1305(read_key), ChaCha20Poly1305(write_key)
        self.rn = self.wn = 0
        self.buf = b""

    def seal(self, data):
        out = b""
        while True:
            chunk, data = data[:0x4000], data[0x4000:]
            head = struct.pack("<H", len(chunk))
            out += head + self.w.encrypt(nonce_counter(self.wn), chunk, head)
            self.wn += 1
            if not data:
                return out

    def open(self, data):
        self.buf += data
        out = b""
        while len(self.buf) >= 2:
            n = struct.unpack("<H", self.buf[:2])[0]
            if len(self.buf) < 2 + n + 16:
                break
            out += self.r.decrypt(nonce_counter(self.rn), self.buf[2:2 + n + 16], self.buf[:2])
            self.rn += 1
            self.buf = self.buf[2 + n + 16:]
        return out


class Rtsp:
    def __init__(self, sock):
        self.s, self.cipher, self.cseq, self.plain = sock, None, 0, b""

    def recv_message(self):
        while True:
            end = self.plain.find(b"\r\n\r\n")
            if end >= 0:
                head = self.plain[:end].decode()
                length = 0
                for line in head.split("\r\n")[1:]:
                    k, _, v = line.partition(":")
                    if k.strip().lower() == "content-length":
                        length = int(v)
                if len(self.plain) >= end + 4 + length:
                    body = self.plain[end + 4:end + 4 + length]
                    self.plain = self.plain[end + 4 + length:]
                    return head, body
            data = self.s.recv(65536)
            if not data:
                raise EOFError("closed")
            self.plain += self.cipher.open(data) if self.cipher else data

    def request(self, method, path, body=b"", ctype="application/x-apple-binary-plist"):
        self.cseq += 1
        head = "%s %s RTSP/1.0\r\nCSeq: %d\r\nContent-Length: %d\r\n" % (method, path, self.cseq, len(body))
        if body:
            head += "Content-Type: %s\r\n" % ctype
        wire = head.encode() + b"\r\n" + body
        self.s.sendall(self.cipher.seal(wire) if self.cipher else wire)
        head, body = self.recv_message()
        status = int(head.split(" ")[1])
        assert ("CSeq: %d" % self.cseq) in head, head
        return status, body


def check(what, cond):
    print(("OK   " if cond else "FAIL ") + what, flush=True)
    if not cond:
        sys.exit(1)


def pair(r):
    """pair-setup (PIN 3939) and pair-verify over r; the control connection is encrypted afterwards. The shared
    secret."""
    # pair-setup
    status, body = r.request("POST", "/pair-setup", tlv((0, b"\0"), (6, b"\1")), "application/octet-stream")
    m2 = untlv(body)
    check("pair-setup M2", status == 200 and m2[6] == b"\2" and 1 <= len(m2[3]) <= NB and len(m2[2]) == 16)
    salt, B = m2[2], int.from_bytes(m2[3], "big")
    user, password = b"Pair-Setup", b"3939"
    a = int.from_bytes(os.urandom(32), "big")
    A = pow(G, a, N)
    k = int.from_bytes(H(tob(N), pad(G)), "big")
    u = int.from_bytes(H(pad(A), pad(B)), "big")
    x = int.from_bytes(H(salt, H(user + b":" + password)), "big")
    S = pow((B - k * pow(G, x, N)) % N, a + u * x, N)
    K = H(tob(S))
    hn, hg = H(tob(N)), H(tob(G))
    M1 = H(bytes(i ^ j for i, j in zip(hn, hg)), H(user), salt, tob(A), tob(B), K)
    status, body = r.request("POST", "/pair-setup", tlv((6, b"\3"), (3, tob(A)), (4, M1)), "application/octet-stream")
    m4 = untlv(body)
    check("pair-setup M4: server proof", m4.get(6) == b"\4" and m4.get(4) == H(tob(A), M1, K))
    ltsk = Ed25519PrivateKey.generate()
    ltpk = ltsk.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    cid = b"8F3A1C55-TEST-PHONE"
    enc_key = hkdf(K, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info")
    sign = ltsk.sign(hkdf(K, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info") + cid + ltpk)
    sub = tlv((1, cid), (3, ltpk), (10, sign))
    sealed = ChaCha20Poly1305(enc_key).encrypt(nonce_label("PS-Msg05"), sub, None)
    status, body = r.request("POST", "/pair-setup", tlv((6, b"\5"), (5, sealed)), "application/octet-stream")
    m6 = untlv(body)
    check("pair-setup M6", m6.get(6) == b"\6")
    sub = untlv(ChaCha20Poly1305(enc_key).decrypt(nonce_label("PS-Msg06"), m6[5], None))
    acc_id, acc_pk = sub[1], sub[3]
    Ed25519PublicKey.from_public_bytes(acc_pk).verify(
        sub[10], hkdf(K, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info") + acc_id + acc_pk)
    check("pair-setup M6: accessory signature (id %s)" % acc_id.decode(), True)

    # pair-verify
    eph = X25519PrivateKey.generate()
    eph_pub = eph.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    status, body = r.request("POST", "/pair-verify", tlv((6, b"\1"), (3, eph_pub)), "application/octet-stream")
    v2 = untlv(body)
    acc_eph = v2[3]
    shared = eph.exchange(X25519PublicKey.from_public_bytes(acc_eph))
    vkey = hkdf(shared, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info")
    sub = untlv(ChaCha20Poly1305(vkey).decrypt(nonce_label("PV-Msg02"), v2[5], None))
    Ed25519PublicKey.from_public_bytes(acc_pk).verify(sub[10], acc_eph + sub[1] + eph_pub)
    check("pair-verify M2: accessory signature", sub[1] == acc_id)
    sig = ltsk.sign(eph_pub + cid + acc_eph)
    sealed = ChaCha20Poly1305(vkey).encrypt(nonce_label("PV-Msg03"), tlv((1, cid), (10, sig)), None)
    status, body = r.request("POST", "/pair-verify", tlv((6, b"\3"), (5, sealed)), "application/octet-stream")
    check("pair-verify M4", untlv(body).get(6) == b"\4")
    r.cipher = Cipher2(hkdf(shared, "Control-Salt", "Control-Read-Encryption-Key"),
                       hkdf(shared, "Control-Salt", "Control-Write-Encryption-Key"))

    return shared, {"ltsk": ltsk, "cid": cid}



def conecta(puerto):
    s = socket.create_connection(("127.0.0.1", 7000))
    s.sendall(struct.pack(">H", puerto))
    s.settimeout(10)
    return s


def verifica(r, d):
    """segunda conexion: solo pair-verify con lo que se emparejo antes"""
    eph = X25519PrivateKey.generate()
    raw = (serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    pub = eph.public_key().public_bytes(*raw)
    v2 = untlv(r.request("POST", "/pair-verify", tlv((6, b"\1"), (3, pub)))[1])
    sh = eph.exchange(X25519PublicKey.from_public_bytes(v2[3]))
    k = hkdf(sh, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info")
    ChaCha20Poly1305(k).decrypt(nonce_label("PV-Msg02"), v2[5], None)
    sig = d["ltsk"].sign(pub + d["cid"] + v2[3])
    c = ChaCha20Poly1305(k).encrypt(nonce_label("PV-Msg03"), tlv((1, d["cid"]), (10, sig)), None)
    return untlv(r.request("POST", "/pair-verify", tlv((6, b"\3"), (5, c)))[1])


def main():
    banco, dirt = sys.argv[1:3]
    os.makedirs(dirt, exist_ok=True)
    volcado, ident, reg = dirt + "/video.h264", dirt + "/identidad.txt", dirt + "/banco.txt"
    if os.path.exists(ident):
        os.unlink(ident)
    log = open(reg, "w")
    p = subprocess.Popen([banco, volcado, ident], stdout=log)
    try:
        prueba(p, banco, volcado, ident, reg)
    finally:
        p.kill()


def espera(reg, que, seg=5):
    fin = time.time() + seg
    while time.time() < fin:
        t = open(reg).read()
        if que in t:
            return t
        time.sleep(0.05)
    check("el banco dice: " + que, False)


def prueba(p, banco, volcado, ident, reg):
    hora = int(espera(reg, "banco: listo").split("hora=")[1].split()[0])
    r = Rtsp(conecta(7000))
    status, body = r.request("GET", "/info")
    info = plistlib.loads(body)
    d = info["displays"][0]
    check("/info 800x480 con ruleta", status == 200 and (d["widthPixels"], d["heightPixels"], d["features"]) == (800, 480, 2))
    shared, datos = pair(r)

    peer = X25519PrivateKey.generate()
    pub = peer.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    status, body = r.request("POST", "/auth-setup", b"\1" + pub, "application/octet-stream")
    suya, cn = body[:32], struct.unpack(">I", body[32:36])[0]
    cert, sn = body[36:36 + cn], struct.unpack(">I", body[36 + cn:40 + cn])[0]
    sh = peer.exchange(X25519PublicKey.from_public_bytes(suya))
    f = Cipher(algorithms.AES(hashlib.sha1(b"AES-KEY" + sh).digest()[:16]),
               modes.CTR(hashlib.sha1(b"AES-IV" + sh).digest()[:16])).decryptor().update(body[40 + cn:])
    clave = ec.derive_private_key(int.from_bytes(b"\x11" * 32, "big"), ec.SECP256R1()).public_key()
    clave.verify(utils.encode_dss_signature(int.from_bytes(f[:32], "big"), int.from_bytes(f[32:], "big")), suya + pub,
                 ec.ECDSA(SHA256()))
    check("auth-setup: certificado y firma MFi P-256 validos", cert == b"certificado de prueba" and sn == 64)

    b = lambda x: plistlib.dumps(x, fmt=plistlib.FMT_BINARY)
    st = plistlib.loads(r.request("SETUP", "/1", b({"timingPort": hora, "features": ["viewAreas", "iAPChannel"], "name": "iPhone \U0001f600", "model": "x"}))[1])
    check("SETUP de sesion %s" % st, st["eventPort"] > 0 and st["timingPort"] > 0 and st["enabledFeatures"] == ["viewAreas"])
    ev = conecta(st["eventPort"])
    evc = Cipher2(hkdf(shared, "Events-Salt", "Events-Write-Encryption-Key"), hkdf(shared, "Events-Salt", "Events-Read-Encryption-Key"))
    cp, cs = 0x1234567890abcdef, 0xfedcba9876543210
    l = plistlib.loads(r.request("SETUP", "/1", b({"streams": [{"type": 110, "streamConnectionID": cp},
        {"type": 100, "audioType": "media", "audioFormat": 0x800, "streamConnectionID": cs - (1 << 64)}]}))[1])["streams"]
    check("SETUP de pantalla y sonido", [x["type"] for x in l] == [110, 100] and l[1]["streamConnectionID"] == cs)
    check("RECORD", r.request("RECORD", "/1")[0] == 200)

    sc = conecta(l[0]["dataPort"])
    k = hkdf(shared, "DataStream-Salt%d" % cp, "DataStream-Output-Encryption-Key")
    sps, pps = bytes.fromhex("6764001facd9405005bb011000000300100000030320f1831960"), bytes.fromhex("68ebecb22c")
    cfg = b"\0" * 16 + b"avcC" + bytes([1, 0x64, 0, 0x1f, 0xff, 0xe1]) + struct.pack(">H", len(sps)) + sps + b"\1" + struct.pack(">H", len(pps)) + pps
    head = bytearray(128)
    struct.pack_into("<I", head, 0, len(cfg))
    head[4] = 1
    sc.sendall(bytes(head) + cfg)
    P = b"\0\0\0\1"
    fuera, t0, total = b"", time.time(), 0
    for i in range(120):                                  # 4 s de video, con imagenes completas de 250 KB
        nal = (b"\x65" if i % 30 == 0 else b"\x41") + os.urandom(250000 if i % 30 == 0 else 12000)
        fuera += (P + sps + P + pps if i % 30 == 0 else b"") + P + nal
        payload = struct.pack(">I", len(nal)) + nal
        head = bytearray(128)
        struct.pack_into("<I", head, 0, len(payload) + 16)
        sc.sendall(bytes(head) + ChaCha20Poly1305(k).encrypt(nonce_counter(i), payload, bytes(head)))
        total += len(payload)
    for _ in range(100):
        if os.path.getsize(volcado) >= len(fuera):
            break
        time.sleep(0.1)
    check("120 imagenes identicas (%.1f MB, %.1f MB/s)" % (total / 1e6, total / 1e6 / (time.time() - t0)), open(volcado, "rb").read() == fuera)

    plain = b""
    while b"hidSendReport" not in plain:
        plain += evc.open(ev.recv(4096))
    cmd = plistlib.loads(plain.partition(b"\r\n\r\n")[2])
    check("giro de ruleta al iPhone", cmd["uuid"] == "2a2a2a2b" and cmd["hidReport"] == b"\0\0\0\1")
    m = b({"type": "modesChanged", "params": {"appStates": []}})
    ev.sendall(evc.seal(b"POST /command RTSP/1.0\r\nCSeq: 9\r\nContent-Length: %d\r\n\r\n" % len(m) + m))
    plain = b""
    while b"\r\n\r\n" not in plain:
        plain += evc.open(ev.recv(4096))
    check("orden del iPhone contestada", plain.startswith(b"RTSP/1.0 200 OK") and b"CSeq: 9" in plain)
    f = plistlib.loads(r.request("POST", "/feedback")[1])["streams"][0]
    check("feedback", f["type"] == 100 and f["sampleRate"] == 44100)
    plain = b""
    while b"forceKeyFrame" not in plain:                  # pantalla quieta: a los 3 s pide otra completa
        plain += evc.open(ev.recv(4096))
    check("pide imagen completa con la pantalla quieta", True)
    espera(reg, "hora preguntada 3")
    espera(reg, "reloj puesto en hora")
    check("reloj comun", True)
    check("TEARDOWN", r.request("TEARDOWN", "/1", b({"streams": [{"type": 110}, {"type": 100}]}))[0] == 200)
    check("reconexion: vale el emparejamiento anterior", verifica(Rtsp(conecta(7000)), datos).get(6) == b"\4")
    p.kill(); p.wait()
    p2 = subprocess.Popen([banco, volcado, ident], stdout=open(reg, "w"))
    try:
        espera(reg, "banco: listo")
        check("tras reiniciar el programa tambien vale", verifica(Rtsp(conecta(7000)), datos).get(6) == b"\4")
        x = conecta(7000)
        x.sendall(os.urandom(30000))
        time.sleep(0.5)
        check("basura: sigue vivo", Rtsp(conecta(7000)).request("GET", "/info")[0] == 200 and p2.poll() is None)
        malo = dict(datos, ltsk=Ed25519PrivateKey.generate())
        check("otro movil sin emparejar: rechazado", verifica(Rtsp(conecta(7000)), malo).get(7) == b"\2")
    finally:
        p2.kill()
    print("TODO OK")


if __name__ == "__main__":
    main()
