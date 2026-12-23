# -*- coding: utf-8 -*-
"""Make port/app/assets/cacert.pem, the certificate authorities online.cpp trusts: the Vita's own
store is too old for today's servers. Keeps the PEM blocks of a copy of Mozilla's list that have
not run out, without the text between them. The default is the copy pip brings along (certifi).

usage: python make_cacert.py [bundle.pem]
"""
import os
import re
import ssl
import sys
import time

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "assets", "cacert.pem")


def main():
    if len(sys.argv) > 1:
        source = sys.argv[1]
    else:
        from pip._vendor import certifi
        source = certifi.where()
    with open(source, encoding="utf-8") as f:
        blocks = re.findall(r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", f.read(), re.S)
    kept = []
    for block in blocks:
        store = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        store.load_verify_locations(cadata=block)
        for ca in store.get_ca_certs():
            if ssl.cert_time_to_seconds(ca["notAfter"]) > time.time():
                kept.append(block)
    with open(OUT, "w", newline="\n") as f:
        f.write("\n".join(kept) + "\n")
    print("%d of %d authorities, %d bytes" % (len(kept), len(blocks), os.path.getsize(OUT)))


if __name__ == "__main__":
    main()
