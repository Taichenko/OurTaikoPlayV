# -*- coding: utf-8 -*-
"""Fetch what a guest's nameplate is made of, for the package: the published set and titles, and the
three files a plate without an account wears (composition/plates, badges and blank). OurTaikoPlay
downloads all of them when it first starts; the Vita does so too (online.cpp, nameplate), and wears
these until it could, or where it never can.

usage: python nameplate_fetch.py --out build/assets/plate

Every file is checked against the hash the set names it by. Asks nothing but the site's public
addresses, without an account.
"""
import argparse
import hashlib
import json
import os
import ssl
import sys
import urllib.request

LINES = ("https://net.ourtaiko.org", "https://otnet.sakura-bot.cn")  # SiteLines
ROOT = "https://distrib.ourtaiko.org/"  # Distribution.CanonicalBase
GUEST = ("composition/plates", "composition/badges", "composition/blank")
CA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "assets", "cacert.pem")


def fetch(url, limit):
    request = urllib.request.Request(url, headers={"User-Agent": "OurTaikoPlay (PS Vita)"})
    with urllib.request.urlopen(request, timeout=30, context=ssl.create_default_context(cafile=CA)) as reply:
        data = reply.read(limit + 1)
    if len(data) > limit:
        raise ValueError("%s is too large" % url)
    return data


def from_site(path):
    for line in LINES:
        try:
            return fetch(line + path, 4 << 20).decode("utf-8")
        except OSError as error:
            failure = error
    raise failure


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", required=True)
    out = parser.parse_args().out
    texts = [from_site("/api/v2/nameplate/set"), from_site("/api/v2/title/items")]
    plates, items = (json.loads(text) for text in texts)
    if plates.get("version") != 1 or "wood" not in [p.get("name") for p in items["presets"]]:
        raise ValueError("a set this game does not read")
    files = {}
    for name in GUEST:
        want = plates["files"][name]
        if len(want) != 64 or want.strip("0123456789abcdef"):
            raise ValueError("%s has no hash" % name)
        data = fetch(ROOT + "nameplate/items/" + want + ".otanim", 8 << 20)
        if hashlib.sha256(data).hexdigest() != want:
            raise ValueError("%s is not what the set says" % name)
        files[want + ".otanim"] = data
    # Everything is here: only now does it take the place of what was.
    os.makedirs(out, exist_ok=True)
    for old in os.listdir(out):
        if old.endswith(".otanim") and old not in files:
            os.remove(os.path.join(out, old))
    for name, data in files.items():
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)
    with open(os.path.join(out, "nameplate-set.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write('{"set":%s,"parts":%s}' % tuple(texts))  # as online.cpp keeps it
    print("nameplates: %d files, %d bytes" % (len(files) + 1, sum(os.path.getsize(os.path.join(out, n)) for n in os.listdir(out))))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError) as error:
        sys.exit("nameplate_fetch: %s" % error)
