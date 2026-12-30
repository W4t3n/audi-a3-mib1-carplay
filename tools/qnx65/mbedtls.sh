#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Compila Mbed TLS 3.6.5 (Apache-2.0 o GPL-2.0-or-later) con mbedtls_mmi.h.
# Uso: mbedtls.sh mmi|pc <carpeta mbedtls-3.6.5> <salida.a>
# Las fuentes no van en el repositorio: https://github.com/Mbed-TLS/mbedtls/releases (mbedtls-3.6.5.tar.bz2)
set -e
D=$(cd "$(dirname "$0")" && pwd)
M=$2; B=$(mktemp -d)
F="aes asn1parse asn1write base64 bignum bignum_core bignum_mod bignum_mod_raw block_cipher cipher cipher_wrap constant_time ctr_drbg
 ecdh ecdsa ecp ecp_curves gcm md oid pem pk pk_ecc pk_wrap pkparse pkwrite platform platform_util rsa rsa_alt_helpers
 sha1 sha256 sha512 ssl_ciphersuites ssl_client ssl_msg ssl_tls ssl_tls12_client x509 x509_create x509_crt x509write x509write_crt"
C="-w -I$M/include -I$M/library -DMBEDTLS_CONFIG_FILE=\"mbedtls_mmi.h\" -I$D"
if [ "$1" = mmi ]; then
  CC="clang --target=armv7a-none-eabi -march=armv7-a -marm -mfloat-abi=softfp -mfpu=vfpv3-d16 -O2 -ffreestanding -fno-builtin
 -fno-stack-protector -fno-pic -fno-exceptions -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-common -I$D/include"
  AR=llvm-ar-18; command -v $AR >/dev/null || AR=llvm-ar
else CC="gcc -g -O2"; AR=ar; fi
# los certificados del iPhone van sin nombre de emisor (igual que los de libimobiledevice) y Mbed TLS solo lo admite en el sujeto
V='s/if ((ret = mbedtls_x509_get_name(&p, p + len, &crt->issuer)) != 0)/if (len \&\& (ret = mbedtls_x509_get_name(\&p, p + len, \&crt->issuer)) != 0)/'
sed "$V" $M/library/x509_crt.c > $B/x509_crt.c
grep -q 'len && (ret = mbedtls_x509_get_name(&p, p + len, &crt->issuer)' $B/x509_crt.c || { echo "ERROR: no encaja el cambio en x509_crt.c"; exit 1; }
for f in $F; do s=$M/library/$f.c; [ $f = x509_crt ] && s=$B/x509_crt.c; $CC $C -c -o $B/$f.o $s; done
rm -f "$3"; $AR rcs "$3" $B/*.o; rm -rf $B
echo "OK: $3"
