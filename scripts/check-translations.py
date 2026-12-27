#!/usr/bin/env python3
"""Fail when a qsTr() string in the app's QML has no translation in a brand .ts file.

lupdate needs Qt; this check does not. It reads every qsTr("…") in the app QML (file name
is the translation context) and looks for a finished translation of that source text in
the same context of each brand/<name>/translations/*.ts. Pass .ts paths to check only those.
A *_en.ts file only gives the source text its plural forms: it needs the texts that hold
"(s)" or "(es)", no translation of it may hold either, and a counted one has two forms.
Calls inside comments are skipped, as lupdate skips them. A source text listed twice in one
context also fails, because lrelease keeps only one of the two.
"""
from __future__ import annotations

import html
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ESCAPES = {"n": "\n", "t": "\t", "\\": "\\", '"': '"', "'": "'"}


def read_literals(text: str, i: int) -> tuple[str, int] | None:
    """Read one or more string literals joined with + from text[i:]."""
    value = ""
    found = False
    while True:
        while i < len(text) and text[i].isspace():
            i += 1
        if i >= len(text) or text[i] not in "\"'":
            return (value, i) if found else None
        quote = text[i]
        i += 1
        while text[i] != quote:
            if text[i] == "\\":
                nxt = text[i + 1]
                if nxt == "u":
                    value += chr(int(text[i + 2:i + 6], 16))
                    i += 6
                    continue
                value += ESCAPES.get(nxt, "\\" + nxt)
                i += 2
            else:
                value += text[i]
                i += 1
        i += 1
        found = True
        j = i
        while j < len(text) and text[j].isspace():
            j += 1
        if j < len(text) and text[j] == "+":
            k = j + 1
            while k < len(text) and text[k].isspace():
                k += 1
            if k < len(text) and text[k] in "\"'":
                i = k
                continue
        return value, i


def strip_comments(text: str) -> str:
    """Blank out // and /* */ comments, leaving string literals alone."""
    out = []
    i = 0
    while i < len(text):
        c = text[i]
        if c in "\"'":
            j = i + 1
            while j < len(text) and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = len(text) if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = len(text) if j < 0 else j + 2
            out.append(" ")
        else:
            out.append(c)
            i += 1
    return "".join(out)


def app_qml(brand: str) -> list[Path]:
    """Shared QML plus the QML of one brand (brand/<brand>/qml)."""
    files = subprocess.check_output(["git", "ls-files", "*.qml"], cwd=ROOT, text=True).split()
    return [ROOT / f for f in files
            if f == "Main.qml" or f.startswith("qml/") or f.startswith(f"brand/{brand}/qml/")]


def wanted(brand: str) -> set[tuple[str, str]]:
    out = set()
    for path in app_qml(brand):
        text = strip_comments(path.read_text(encoding="utf-8"))
        for m in re.finditer(r"\bqsTr\s*\(", text):
            lit = read_literals(text, m.end())
            if lit:
                out.add((path.stem, lit[0]))
    return out


def translated(ts_path: Path) -> set[tuple[str, str]]:
    text = ts_path.read_text(encoding="utf-8")
    out = set()
    for ctx in re.finditer(r"<context>\s*<name>(.*?)</name>(.*?)</context>", text, re.S):
        for msg in re.finditer(r"<message[^>]*>(.*?)</message>", ctx.group(2), re.S):
            body = msg.group(1)
            tr = re.search(r"<translation(?P<attr>[^>]*)>(?P<val>.*?)</translation>", body, re.S)
            if not tr or "unfinished" in tr.group("attr") or "vanished" in tr.group("attr") \
                    or "obsolete" in tr.group("attr") or not tr.group("val").strip():
                continue
            src = html.unescape(re.search(r"<source>(.*?)</source>", body, re.S).group(1))
            out.add((ctx.group(1), src))
    return out


def duplicates(ts_path: Path) -> list[tuple[str, str]]:
    """(context, source) pairs listed more than once, whatever their state."""
    text = ts_path.read_text(encoding="utf-8")
    seen: set[tuple[str, str]] = set()
    dup = []
    for ctx in re.finditer(r"<context>\s*<name>(.*?)</name>(.*?)</context>", text, re.S):
        for msg in re.finditer(r"<message[^>]*>(.*?)</message>", ctx.group(2), re.S):
            body = msg.group(1)
            src = html.unescape(re.search(r"<source>(.*?)</source>", body, re.S).group(1))
            com = re.search(r"<comment>(.*?)</comment>", body, re.S)
            key = (ctx.group(1), src + ("\0" + com.group(1) if com else ""))
            if key in seen:
                dup.append((ctx.group(1), src))
            seen.add(key)
    return dup


# Words of a language not to use, so that one thing keeps one name: Ukrainian says "надіслати"
UNWANTED = {"ua": re.compile("[Вв]ідправ")}


def unwanted(ts_path: Path) -> list[str]:
    """Translations in use that hold a word their language is not to use."""
    pattern = UNWANTED.get(ts_path.stem.rsplit("_", 1)[-1])
    if not pattern:
        return []
    text = ts_path.read_text(encoding="utf-8")
    found = []
    for tr in re.finditer(r"<translation(?P<attr>[^>]*)>(?P<val>.*?)</translation>", text, re.S):
        if "vanished" not in tr.group("attr") and "obsolete" not in tr.group("attr") \
                and pattern.search(tr.group("val")):
            found.append(html.unescape(tr.group("val")))
    return found


# "1 photo(s)" is not English. "http(s)" is not a plural
PLURAL = re.compile(r"(?<!http)\((?:s|es)\)")


def english_wanted(en_path: Path, need: set[tuple[str, str]]) -> set[tuple[str, str]]:
    """The texts with a plural, from the QML and from the other languages' files (C++ too)."""
    for other in en_path.parent.glob("*.ts"):
        if not other.stem.endswith("_en"):
            need = need | translated(other)
    return {(ctx, src) for ctx, src in need if PLURAL.search(src)}


def english_faults(ts_path: Path) -> list[str]:
    text = ts_path.read_text(encoding="utf-8")
    found = []
    for msg in re.finditer(r"<message(?P<attr>[^>]*)>(?P<body>.*?)</message>", text, re.S):
        tr = re.search(r"<translation[^>]*>(.*?)</translation>", msg.group("body"), re.S)
        value = html.unescape(tr.group(1)) if tr else ""
        if PLURAL.search(value):
            found.append(f"a plural left unsaid: {value!r}")
        if 'numerus="yes"' in msg.group("attr") and value.count("<numerusform>") != 2:
            found.append(f"English has two plural forms: {value!r}")
    return found


def main() -> int:
    ts_files = [Path(a).resolve() for a in sys.argv[1:]] \
        or sorted(ROOT.glob("brand/*/translations/*.ts"))
    bad = 0
    checked = 0
    for ts in ts_files:
        # brand/<brand>/translations/<file>.ts: the brand adds its own QML
        brand = ts.parent.parent.name
        need = wanted(brand)
        if ts.stem.endswith("_en"):
            need = english_wanted(ts, need)
            for fault in english_faults(ts):
                print(f"{ts}: {fault}")
                bad += 1
        checked += len(need)
        missing = sorted(need - translated(ts))
        for ctx, src in missing:
            print(f"{ts}: {ctx}: no translation for {src!r}")
        bad += len(missing)
        for value in unwanted(ts):
            print(f"{ts}: a word not to use: {value!r}")
            bad += 1
        for ctx, src in duplicates(ts):
            print(f"{ts}: {ctx}: {src!r} is listed twice")
            bad += 1
    if bad:
        print(f"check-translations: {bad} problem(s)")
        return 1
    print(f"check-translations: {checked} QML strings translated in {len(ts_files)} file(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
