#!/bin/sh
# mkta.sh - write net/trust_anchors.h: the root certificates the app trusts, as BearSSL trust anchors.
# Run in the build image (make ta): it builds BearSSL's brssl tool for this PC and reads the roots from the image's
# ca-certificates package (Mozilla's list). Only the roots Domino's hosts chain to today (Sectigo's R46, cross-signed by
# USERTrust) and the ones they could move to (Sectigo, DigiCert, Amazon, Google Trust Services, Let's Encrypt) are taken.
set -e
cd "$(dirname "$0")/.."
D=/usr/share/ca-certificates/mozilla
ROOTS="USERTrust_RSA_Certification_Authority USERTrust_ECC_Certification_Authority
Sectigo_Public_Server_Authentication_Root_R46 Sectigo_Public_Server_Authentication_Root_E46
DigiCert_Global_Root_CA DigiCert_Global_Root_G2 DigiCert_Global_Root_G3
Amazon_Root_CA_1 Amazon_Root_CA_2 Amazon_Root_CA_3 Amazon_Root_CA_4
GTS_Root_R1 GTS_Root_R3 GTS_Root_R4 ISRG_Root_X1 ISRG_Root_X2"
mkdir -p build/host
[ -x build/host/brssl ] || cc -O1 -w -Ivendor/bearssl/inc -Ivendor/bearssl/src -o build/host/brssl vendor/bearssl/tools/*.c vendor/bearssl/src/*.c vendor/bearssl/src/*/*.c
FILES=""; NAMES=""
for r in $ROOTS; do
    if [ -f "$D/$r.crt" ]; then FILES="$FILES $D/$r.crt"; NAMES="$NAMES $r"; else echo "mkta: no $r in this image, skipped" >&2; fi
done
{
    echo "// trust_anchors.h - the root certificates the app trusts (made by tools/mkta.sh: don't edit)."
    echo "// From ca-certificates $(dpkg-query -W -f='${Version}' ca-certificates):"
    for n in $NAMES; do echo "//   $n"; done
    echo '#include "bearssl.h"'
    build/host/brssl ta $FILES
} > net/trust_anchors.h
echo "net/trust_anchors.h: $(grep -c 'BR_KEYTYPE' net/trust_anchors.h) anchors"
