#!/usr/bin/env python3
"""Every character the interface can draw has to be a glyph the atlas carries.

The window builds its atlas from ImGui's default Latin range (0x20-0xFF) with
the Arabic ranges merged in (see src/ui/app_ui.cpp). Anything outside those
comes out as a literal "?" on screen - the browser the design was drawn in
silently fell back to a system face, so a missing arrow only shows up in the
built app. This check reads the ranges straight out of app_ui.cpp, collects
every non-ASCII character in the interface's own string literals, and fails
naming each character the atlas cannot draw.

Run: python scripts/glyph_coverage.py
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
UI = ROOT / "src" / "ui"


def ranges_from_source():
    src = (UI / "app_ui.cpp").read_text(encoding="utf-8", errors="replace")
    if "GetGlyphRangesDefault()" not in src:
        sys.exit("glyph check: app_ui.cpp no longer uses GetGlyphRangesDefault(); update this check")
    # ImGui's default range: Basic Latin + Latin-1 Supplement.
    spans = [(0x20, 0xFF)]
    m = re.search(r"arRanges\[\]\s*=\s*\{([^}]*)\}", src)
    if m:
        nums = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", m.group(1))]
        spans += [(nums[i], nums[i + 1]) for i in range(0, len(nums) - 1, 2)]
    return spans


ESCAPE = re.compile(r"\\x([0-9A-Fa-f]{2})|\\u([0-9A-Fa-f]{4})|\\U([0-9A-Fa-f]{8})|\\.")


def decode(lit):
    """A C string literal's real characters.

    The arrows the design emits are written as UTF-8 bytes (\\xE2\\x86\\x91),
    which are plain ASCII in the source and invisible to a character scan that
    does not decode them first - that is how a "?" glyph reached the window.
    """
    out = []
    raw = bytearray()

    def flush():
        if raw:
            out.append(raw.decode("utf-8", "replace"))
            raw.clear()

    i = 0
    while i < len(lit):
        if lit[i] == "\\" and i + 1 < len(lit):
            m = ESCAPE.match(lit, i)
            if m:
                if m.group(1):
                    raw.append(int(m.group(1), 16))
                elif m.group(2):
                    flush(); out.append(chr(int(m.group(2), 16)))
                elif m.group(3):
                    flush(); out.append(chr(int(m.group(3), 16)))
                else:
                    flush(); out.append({"n": "\n", "t": "\t", "0": "\0"}.get(m.group(0)[1], m.group(0)[1]))
                i = m.end()
                continue
        flush()
        out.append(lit[i])
        i += 1
    flush()
    return "".join(out)


def literals(path):
    """String literals in the file, with their line numbers."""
    text = path.read_text(encoding="utf-8", errors="replace")
    for n, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith("//"):
            continue
        for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', line):
            yield n, decode(lit)


def main():
    spans = ranges_from_source()
    bad = {}
    checked = 0
    for path in sorted(UI.glob("*.cpp")):
        for line, lit in literals(path):
            for ch in lit:
                cp = ord(ch)
                if cp < 0x80:
                    continue
                checked += 1
                if not any(lo <= cp <= hi for lo, hi in spans):
                    bad.setdefault((ch, cp), []).append(f"{path.name}:{line}")
    print(f"glyph check: {checked} non-ASCII characters in the interface, "
          f"atlas covers {', '.join(f'U+{lo:04X}-U+{hi:04X}' for lo, hi in spans)}")
    if not bad:
        print("glyph check: every character the interface draws is a glyph the atlas carries")
        return 0
    print(f"glyph check: {len(bad)} character(s) the atlas cannot draw - they render as '?'")
    for (ch, cp), where in sorted(bad.items(), key=lambda kv: kv[0][1]):
        name = f"U+{cp:04X}"
        print(f"  {ch!r} {name}  {len(where)} place(s): {', '.join(where[:4])}"
              + (" ..." if len(where) > 4 else ""))
    return 1


if __name__ == "__main__":
    sys.exit(main())
