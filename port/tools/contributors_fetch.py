#!/usr/bin/env python
"""Fetches the people the title page thanks: port/app/assets/title/Contributors.json, which title_bake.py draws.

Upstream runs its Tools/fetch_contributors.py before every build; the file in its repository is only the last
snapshot. This runs that very script's rules, with its Tools/contributors.config.json, and keeps the answer
with the port, so that a build needs no network. Contributors.txt next to it says when and from what it came:
every account GitHub listed, those left out too. Nothing is written unless all of it could be fetched.

usage: python contributors_fetch.py        (then port/scripts/build.sh, and commit what changed)

Set GITHUB_TOKEN (or GH_TOKEN) to lift the API's 60 requests an hour. It is sent to api.github.com only.
"""
import datetime
import importlib.util
import json
import os
import subprocess
import sys

from otpv_paths import CONTRIBUTORS, UPSTREAM


def main():
    script = os.path.join(UPSTREAM, "Tools", "fetch_contributors.py")
    sys.dont_write_bytecode = True  # nothing is written to upstream's checkout
    spec = importlib.util.spec_from_file_location("fetch_contributors", script)
    upstream = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(upstream)
    with open(os.path.join(UPSTREAM, "Tools", "contributors.config.json"), encoding="utf-8") as f:
        config = json.load(f)

    listed, ask = {}, upstream.api  # login: [type, commits in each repository]

    def api(path):
        answer = ask(path)
        for i, repository in enumerate(config["repositories"]):
            if path.startswith("/repos/%s/contributors?" % repository):
                for c in answer:
                    kind = c.get("type") or "?"
                    listed.setdefault(c.get("login") or "(anonymous)", [kind, [0] * len(config["repositories"])])[1][i] += c["contributions"]
        return answer

    upstream.api = api
    people = upstream.contributors(config)
    if not people:
        raise SystemExit("contributors_fetch: GitHub listed nobody; keeping what there is")

    commit = subprocess.run(["git", "-C", UPSTREAM, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    excluded = {login.lower() for login in config.get("exclude", [])}
    place = {p["login"]: i + 1 for i, p in enumerate(people)}
    lines = ["Contributors.json: written by port/tools/contributors_fetch.py, which is also how to make it anew.",
             "Fetched %s from api.github.com by the rules of" % datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M UTC"),
             "OurTaiko/OurTaikoPlay %s," % (commit or "(unknown commit)"),
             "Tools/fetch_contributors.py and Tools/contributors.config.json: commits across the repositories, most first.",
             "", "place  commits  login (type): " + ", ".join(config["repositories"])]
    for login, (kind, commits) in sorted(listed.items(), key=lambda p: (-sum(p[1][1]), p[0].lower())):
        why = "" if login in place else "   left out: " + ("exclude" if login.lower() in excluded else "no user")
        lines.append("%5s  %7d  %s (%s): %s%s" % (place.get(login, "-"), sum(commits), login, kind, ", ".join(map(str, commits)), why))

    os.makedirs(os.path.dirname(CONTRIBUTORS), exist_ok=True)
    for path, text in ((CONTRIBUTORS, json.dumps({"contributors": people}, ensure_ascii=False, indent=1)),
                       (os.path.splitext(CONTRIBUTORS)[0] + ".txt", "\n".join(lines))):
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text + "\n")
    print("\n".join(lines[5:]))


if __name__ == "__main__":
    main()
