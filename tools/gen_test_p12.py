#!/usr/bin/env python3
"""Generate a self-signed test keystore (PKCS#12) for apksigner.

Requires the `cryptography` package:  python -m pip install cryptography

Usage:
  gen_test_p12.py --out build/signing/test.p12 [--password android]
"""
import argparse
import os
import sys
from datetime import datetime, timedelta, timezone


def main():
    ap = argparse.ArgumentParser(description="Generate a self-signed test PKCS#12 keystore for apksigner")
    ap.add_argument("--out", required=True, help="output .p12 path (parent dirs are created)")
    ap.add_argument("--password", default="android", help="keystore password (default: android)")
    ap.add_argument("--common-name", default="naiwa test")
    ap.add_argument("--days", type=int, default=10000)
    args = ap.parse_args()

    try:
        from cryptography import x509
        from cryptography.hazmat.primitives import hashes, serialization
        from cryptography.hazmat.primitives.asymmetric import rsa
        import cryptography.hazmat.primitives.serialization.pkcs12 as pkcs12
        from cryptography.x509.oid import NameOID
    except ImportError as e:
        sys.stderr.write("gen_test_p12: error: missing dependency (%s); run: python -m pip install cryptography\n" % e)
        return 2

    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    subject = issuer = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, args.common_name)])
    now = datetime.now(timezone.utc)
    cert = (
        x509.CertificateBuilder()
        .subject_name(subject)
        .issuer_name(issuer)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - timedelta(days=1))
        .not_valid_after(now + timedelta(days=args.days))
        .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
        .sign(key, hashes.SHA256())
    )
    data = pkcs12.serialize_key_and_certificates(
        b"naiwa", key, cert, None, serialization.BestAvailableEncryption(args.password.encode("utf-8")))
    out = os.path.abspath(args.out)
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    with open(out, "wb") as f:
        f.write(data)
    print("wrote %s (%d bytes)" % (out, len(data)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
