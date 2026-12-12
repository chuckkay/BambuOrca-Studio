#!/usr/bin/env python3
"""BambuOrca-Studio CI preflight: every literal icon name the GUI asks for must exist.

Scans src/slic3r/GUI and src/bambuorca for literal bitmap names passed to
new_optgroup(), create_scaled_bitmap(), ScalableBitmap(), load_svg() and
add_options_page(), and checks resources/images/<name>.svg or .png exists.
A missing icon crashed BambuOrca-Studio at startup once (param_overhang.svg).

Names in ALLOWED_MISSING are upstream Bambu Studio references that are already
missing upstream (or built at run time) and are not ours to fix.
Exit code 1 lists every missing name with file:line.
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
IMAGES = os.path.join(ROOT, "resources", "images")
SCAN_DIRS = [os.path.join(ROOT, "src", "slic3r", "GUI"), os.path.join(ROOT, "src", "bambuorca")]

STR = r'L?"([A-Za-z0-9_\-\.]+)"'
PATTERNS = [
    # new_optgroup(L("Title"), L"icon" ...) / new_optgroup(_L("Title"), "icon")
    re.compile(r'new_optgroup\(\s*(?:_?L\("(?:[^"\\]|\\.)*"\)|"(?:[^"\\]|\\.)*")\s*,\s*' + STR),
    # add_options_page(L("Title"), "icon")
    re.compile(r'add_options_page\(\s*(?:_?L\("(?:[^"\\]|\\.)*"\)|"(?:[^"\\]|\\.)*")\s*,\s*' + STR),
    re.compile(r'create_scaled_bitmap\(\s*' + STR),
    re.compile(r'ScalableBitmap\(\s*[A-Za-z_][A-Za-z0-9_>\-\.\(\)]*\s*,\s*' + STR),
    re.compile(r'load_svg\(\s*' + STR),
]

ALLOWED_MISSING = set(
    line.strip()
    for line in open(os.path.join(os.path.dirname(__file__), "icon_allowlist.txt"), encoding="utf-8")
    if line.strip() and not line.startswith("#")
) if os.path.exists(os.path.join(os.path.dirname(__file__), "icon_allowlist.txt")) else set()


def icon_exists(name):
    base = name[:-4] if name.endswith((".svg", ".png")) else name
    for ext in (".svg", ".png"):
        if os.path.isfile(os.path.join(IMAGES, base + ext)):
            return True
    return os.path.isfile(os.path.join(IMAGES, name))


def main():
    if not os.path.isdir(IMAGES):
        print("resources/images not found at " + IMAGES)
        return 1
    missing = {}
    checked = 0
    for scan_dir in SCAN_DIRS:
        for dirpath, _dirs, files in os.walk(scan_dir):
            for fn in files:
                if not fn.endswith((".cpp", ".hpp", ".h")):
                    continue
                path = os.path.join(dirpath, fn)
                with open(path, encoding="utf-8", errors="replace") as fh:
                    for lineno, line in enumerate(fh, 1):
                        if line.lstrip().startswith("//"):
                            continue
                        for pat in PATTERNS:
                            for m in pat.finditer(line):
                                name = m.group(1)
                                if not name:
                                    continue
                                checked += 1
                                if not icon_exists(name) and name not in ALLOWED_MISSING:
                                    rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
                                    missing.setdefault(name, []).append(rel + ":" + str(lineno))
    print("Checked %d literal icon references." % checked)
    if missing:
        print("Missing icons in resources/images (add the .svg/.png or fix the name):")
        for name in sorted(missing):
            print("  %s  <- %s" % (name, ", ".join(missing[name][:5])))
        return 1
    print("All referenced icons exist.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
