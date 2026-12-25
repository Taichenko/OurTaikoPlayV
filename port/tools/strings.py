# -*- coding: utf-8 -*-
"""The interface's texts (port/app/src/lang.h): makes lang_table.h of port/app/i18n/*.csv, and checks them.

  python strings.py            writes port/app/src/lang_table.h, then checks
  python strings.py --check    only checks, the table too; exit code 1 when anything is wrong
  python strings.py --missing  what is marked in the sources and in no csv, as csv rows: with upstream's translation
                               where OurTaikoPlay has that Chinese text, and all of them to choose from (in the
                               comment) where it has several

A row is `context,zh,en,ja,upstream,comment`: zh as in the sources, `context` only for TRC and NC_. `upstream` names
the text of OurTaikoPlay it is, as Table/key; then zh, en and ja are that text's, which is checked where its checkout is
at hand. A text with a %-conversion is none of theirs, who write {0}: it names the one it is from in the comment.
Checked besides: every marked text has a row and every row is used; no Chinese or Japanese text is left unmarked; the
same %-conversions in the same order in every language; the fonts have the characters.

A text that is no interface text, or that is the same in every language, says so on its line: // lang: keep
"""
import argparse
import csv
import glob
import os
import re
import sys

from otpv_paths import GAME, ROOT

SRC = os.path.join(ROOT, "port", "app", "src")
TABLES = os.path.join(ROOT, "port", "app", "i18n")
OUT = os.path.join(SRC, "lang_table.h")
FACES = os.path.join(ROOT, "build", "assets", "fonts", "faces.bin")
UPSTREAM = os.path.join(GAME, "Localization", "Strings")
FIELDS = ["context", "zh", "en", "ja", "upstream", "comment"]
KEEP_FILES = {"lang.c", "lang_table.h", "main_host.c"}

LITERALS = r'((?:"(?:[^"\\\n]|\\.)*"\s*)+)'
MARKED = re.compile(r"\b(?:tr|N_)\(\s*" + LITERALS + r"\)|\b(?:TRC|NC_)\(\s*" + LITERALS + r",\s*" + LITERALS + r"\)")
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
HAN_KANA = re.compile("[\u3040-\u30ff\u4e00-\u9fff]")
CONVERSION = re.compile(r"%(?:%|[-+#0]*(?:\*|\d+)?(?:\.(?:\*|\d+))?(?:hh|h|ll|l|z)?[a-zA-Z])")
COMMENT = re.compile(r'"(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\'|//[^\n]*|/\*.*?\*/', re.S)


def unescape(literals):
    text = "".join(LITERAL.findall(literals))
    plain = {"n": "\n", "t": "\t", '"': '"', "\\": "\\"}
    return re.sub(r"\\(.)", lambda m: plain[m.group(1)], text)


def escape(text):
    return text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t")


def sources():
    for path in sorted(glob.glob(os.path.join(SRC, "*.[ch]")) + glob.glob(os.path.join(SRC, "*.cpp"))):
        if os.path.basename(path) not in KEEP_FILES:
            with open(path, encoding="utf-8") as f:
                yield os.path.basename(path), f.read()


def scan():
    """What is marked, {(context, zh): "file:line"}, and what is not but looks as if it should be."""
    marked, loose = {}, []
    for name, text in sources():
        kept = {i for i, line in enumerate(text.split("\n")) if "lang: keep" in line}
        code = COMMENT.sub(lambda m: m.group(0) if m.group(0)[0] in "\"'" else re.sub(r"[^\n]", " ", m.group(0)), text)
        line_of = lambda at: code.count("\n", 0, at)
        def take(m):
            key = ("", unescape(m.group(1))) if m.group(1) else (unescape(m.group(2)), unescape(m.group(3)))
            marked.setdefault(key, f"{name}:{line_of(m.start()) + 1}")
            return re.sub(r"[^\n]", " ", m.group(0))
        rest = MARKED.sub(take, code)
        for m in LITERAL.finditer(rest):
            line = line_of(m.start())
            if HAN_KANA.search(m.group(1)) and line not in kept:
                loose.append(f"{name}:{line + 1}: not marked: {m.group(1)}")
    return marked, loose


def rows():
    out, wrong = {}, []
    for path in sorted(glob.glob(os.path.join(TABLES, "*.csv"))):
        name = os.path.basename(path)
        with open(path, encoding="utf-8", newline="") as f:
            reader = csv.DictReader(f)
            if reader.fieldnames != FIELDS:
                wrong.append(f"{name}: the columns are not {','.join(FIELDS)}")
                continue
            for row in reader:
                key = (row["context"], row["zh"])
                where = f"{name}: {row['zh']!r}" + (f" ({row['context']})" if row["context"] else "")
                if key in out:
                    wrong.append(f"{where}: already in {out[key]['file']}")
                    continue
                row["file"], row["where"] = name, where
                out[key] = row
    return out, wrong


def read_upstream():
    upstream = {}
    for path in glob.glob(os.path.join(UPSTREAM, "*.csv")):
        with open(path, encoding="utf-8-sig", newline="") as f:
            for row in csv.DictReader(f):
                upstream[os.path.basename(path)[:-4] + "/" + row["key"]] = row
    return upstream


def suggestion(zh, upstream):
    found = [(name, row["en"], row["ja"]) for name, row in sorted(upstream.items()) if row["zh-Hans"] == zh]
    if len({(en, ja) for _, en, ja in found}) == 1:
        return [found[0][1], found[0][2], found[0][0], ""]
    return ["", "", "", " | ".join(f"{name}: {en} / {ja}" for name, en, ja in found)]


def conversions(text):
    return [c for c in CONVERSION.findall(text) if c != "%%"]  # takes nothing: ％ is a character in the others


def check_rows(table):
    wrong = []
    upstream = read_upstream()
    faces = open(FACES, "rb").read() if os.path.exists(FACES) else None
    for row in table.values():
        for lang in ("en", "ja"):
            text = row[lang]
            if not text:
                wrong.append(f"{row['where']}: no {lang}")
            if conversions(text) != conversions(row["zh"]):
                wrong.append(f"{row['where']}: other %-conversions in {lang}: {text}")
            if faces:
                lost = [c for c in text if c != "\n" and (ord(c) > 0xFFFF or not faces[ord(c)] >> 2)]
                if lost:
                    wrong.append(f"{row['where']}: no font has {''.join(lost)!r} of {lang}")
        if HAN_KANA.search(row["en"]) and "lang: keep" not in row["comment"]:
            wrong.append(f"{row['where']}: the English is not: {row['en']}")
        if row["upstream"] and upstream:
            theirs = upstream.get(row["upstream"])
            if not theirs:
                wrong.append(f"{row['where']}: upstream has no {row['upstream']}")
            elif (theirs["zh-Hans"], theirs["en"], theirs["ja"]) != (row["zh"], row["en"], row["ja"]):
                wrong.append(f"{row['where']}: {row['upstream']} is {theirs['zh-Hans']!r}, {theirs['en']!r}, {theirs['ja']!r}")
    return wrong


def table_text(table):
    lines = ["// Generated by port/tools/strings.py -- do not edit.", "#ifndef OTPV_LANG_TABLE_H", "#define OTPV_LANG_TABLE_H", "",
             "// The Chinese, with its context before a \\004, the English, the Japanese; in strcmp's order.",
             f"#define OTPV_TEXTS {len(table)}", f"static const char* const otpv_texts[{max(1, len(table))}][3] = {{"]
    full = lambda key: (key[0] + "\004" if key[0] else "") + key[1]
    for key in sorted(table, key=lambda k: full(k).encode()):
        zh = f'"{escape(key[0])}\\004" "{escape(key[1])}"' if key[0] else f'"{escape(key[1])}"'
        lines.append(f'    {{{zh}, "{escape(table[key]["en"])}", "{escape(table[key]["ja"])}"}},')
    return "\n".join(lines + ["};", "", "#endif  // OTPV_LANG_TABLE_H", ""])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--missing", action="store_true")
    args = ap.parse_args()
    marked, loose = scan()
    table, wrong = rows()
    missing = [key for key in marked if key not in table]
    if args.missing:
        out = csv.writer(sys.stdout, lineterminator="\n")
        upstream = read_upstream()
        for key in missing:
            out.writerow([*key, *suggestion(key[1], upstream)])
        return 0
    text = table_text(table)
    if args.check:
        if not os.path.exists(OUT) or open(OUT, encoding="utf-8").read() != text:
            wrong.append("lang_table.h is not what the tables make: run port/tools/strings.py")
    else:
        with open(OUT, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    wrong += check_rows(table)
    wrong += [f"{marked[key]}: in no table: {key[1]!r}" for key in missing]
    wrong += [f"{table[key]['where']}: nothing asks for it" for key in table if key not in marked]
    wrong += loose
    for line in wrong:
        print(line)
    print(f"strings: {len(table)} texts, {len(marked)} asked for, {len(loose)} not marked, {len(wrong)} wrong")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
