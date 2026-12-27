#!/usr/bin/env python3
"""Every sheet of Main.qml must be closed by Back before Back moves the screen behind it.

Usage: scripts/check-back-closes-sheets.py
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# The pack picker is closed by its own test of whether any of its overlays is open
OWN_HANDLING = {"packPicker"}

main = (ROOT / "Main.qml").read_text()
sheet_types = {"KSheet"} | {
    path.stem
    for path in (ROOT / "qml" / "sheets").glob("*.qml")
    if re.search(r"^KSheet \{", path.read_text(), re.MULTILINE)
}
ids = [
    found.group(2)
    for found in re.finditer(r"^\s*(\w+) \{\n\s*id: (\w+)", main, re.MULTILINE)
    if found.group(1) in sheet_types
]
closing = main[main.index("    onClosing:"):]
listed = set(re.findall(r"(\w+)\.opened", closing))
for group in re.findall(r"for \(const sheet of \[([^\]]*)\]\)", closing):
    listed.update(part.strip() for part in group.split(","))
missing = [name for name in ids if name not in OWN_HANDLING and name not in listed]
for name in missing:
    print(f"Main.qml: onClosing does not close {name}")
print(f"check-back-closes-sheets: {len(ids)} sheets, {len(missing)} not closed by Back")
sys.exit(1 if missing or not ids else 0)
