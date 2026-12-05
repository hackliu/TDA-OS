#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate the build-time password defaults (salted PBKDF2 hash)."""
import argparse
import hashlib
import os
import sys

DEFAULT_PASSWORD = b"cesi@1234"
ITERATIONS = 120000


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    salt = os.urandom(16)
    digest = hashlib.pbkdf2_hmac("sha256", DEFAULT_PASSWORD, salt, ITERATIONS, 32)
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "w", encoding="ascii") as fh:
        fh.write("#ifndef TDA_DEFAULTS_H\n#define TDA_DEFAULTS_H\n")
        fh.write('#define TDA_DEFAULT_PW_SALT "%s"\n' % salt.hex())
        fh.write('#define TDA_DEFAULT_PW_HASH "%s"\n' % digest.hex())
        fh.write("#define TDA_DEFAULT_PW_ITER %d\n" % ITERATIONS)
        fh.write("#endif\n")
    print("default password hash written to %s" % args.out)


if __name__ == "__main__":
    sys.exit(main())
